// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "vehicle_model.hpp"
#include "soldier_contact.hpp"
#include "positional_physics.hpp"
#include "soldier_response.hpp"
#include <array>
#include <optional>
namespace bf {
// RotationalBundleTemplate's positive-only setter and handleUpdate modifier.
// The caller applies this before taking the old-angle snapshot, and only when
// at least one maxSpeed is nonzero. A real root physics velocity is required.
float originalLesserYawAtSpeed(const VehicleNode&);
void applyOriginalLesserYaw(float& yaw,float threshold,std::optional<V3> rootVelocity);
// Recovered arithmetic components, not a replacement for the original object
// manager or collision dispatch. Inputs must come from the selected live node.
struct ResettingVehicleAxis {
    float minimum=0,maximum=0,acceleration=0,angle=0;
    float constantRotation=0;
    bool rememberExcessInput=false;
    float excessInput=0;
    static ResettingVehicleAxis fromTemplate(const VehicleNode&,unsigned axis);
    static ResettingVehicleAxis load(const VehicleNode&,unsigned axis);
    float update(float input,float seconds); // returns the angle before clipping
};
// Non-resetting calculateAndClipAngle branch used by Willy's camera. Unlike
// steering, input requests angular SPEED, and releasing input preserves angle.
// Caller handles RotationalBundle's maxSpeed==0 axis-dispatch gate.
struct RateVehicleAxis {
    float minimum=0,maximum=0,maxSpeed=0,acceleration=0,constantRotation=0;
    float angle=0,speed=0;
    bool rememberExcessInput=false;
    float excessInput=0;
    static RateVehicleAxis fromTemplate(const VehicleNode&,unsigned axis);
    static RateVehicleAxis load(const VehicleNode&,unsigned axis);
    float update(float input,float seconds); // returns the angle before clipping
    float updateResetting(float input,float seconds);
};
// Shared input accumulator from calculateAndClipAngle. The caller must apply
// its disabled-axis/zero-acceleration-and-constant gates before consuming it.
float originalVehicleAxisInput(float input,bool remember,float& excess);
struct VehicleTurretInput;
struct CarEngineSettings {
    RateVehicleAxis throttle;
    float torque,differential,gearUp,gearDown,clutchTime=1;
    unsigned gears;
    static unsigned gearCount(const VehicleNode&);
    static CarEngineSettings fromTemplate(const VehicleNode&);
    static CarEngineSettings load(const VehicleNode&);
};
struct CarEngine {
    explicit CarEngine(CarEngineSettings);
    CarEngineSettings settings;
    float rpm=0,feedback=0,previousFeedback=0,feedbackCount=0,clutch=1;
    unsigned gear=1;
    bool running=false,disabled=false,braking=false;
    uint8_t feedbackType=2;
    float heat=0,heatIncrement=-1,coolingFactor=0;
    bool inputOccupied=false;
    void setOccupied(bool occupied,bool disabled);
    RateVehicleAxis yaw,pitch;
    std::array<unsigned,3> bindings{55,55,55};
    V3 sampled={0,0,0};
    bool automaticReset=true;
    float normalizedYaw=0;
    void configure(const VehicleNode&);
    void sampleInput(const VehicleTurretInput&);
    void clearInput(){sampled={0,0,0};}
    void updateControls(float seconds);
    float applyHeat(float nextRPM);
    void inputUpdate(float throttle,float seconds);
    float currentRatio() const;
    float currentTorque() const;
    float differentialRPM(float relativeWheelX) const;
    float wheelFeedback(V3 correction,V3 forward);
    // Both wheeled types set bit2: c_ETCar == 2, c_ETTank == 6.
    // Tank bit4 changes accumulation to a signed extremum AFTER clamping.
    static std::array<float,101> torqueCurve();
    static std::array<float,101> ratioCurve();
};
struct VehicleWheelRequest {V3 correction,rollingVelocity;};
ContactLimits vehicleContactLimits(float normalY,float friction,float simulationFps);
VehicleWheelRequest vehicleWheelRequest(uint8_t grip,V3 slip,V3 normal,V3 forward,V3 right,
    const CarEngine* engine=nullptr,std::optional<float> differentialRPM=std::nullopt);
float spinVehicleWheel(float angle,float speed,const GeometryBounds&);
struct VehicleSpring {
    static uint8_t initialGrip(const VehicleNode&);
    V3 rest,previousError={0,0,0};
    float strength,damping;
    struct Result {V3 error,arm,acceleration;};
    // The caller resets the spring's relative transform to identity + rest
    // before applying this acceleration to the root. Sleeping skips both.
    Result update(M4 parentWorld,V3 rootPosition,V3 springWorldPosition,float gravity,float seconds);
};
struct VehicleRotation {
    V3 velocity={0,0,0},acceleration={0,0,0};
    V3 centerOfMassOffset={0,0,0};
    bool rotatesPose()const;
    void addAcceleration(PositionalPhysics&,V3 rootRelativeArm,V3 contribution);
    void applyDrag(simd::float3x3,const GeometryBounds&,float immersion,float drag,float mass);
    // Geometry-derived and constant-inertia branches; clears
    // rotational force accumulators and the shared friction sample count.
    simd::float3x3 integrate(PositionalPhysics&,simd::float3x3,const std::optional<GeometryBounds>&,V3 inertiaModifier,float seconds);
};
struct VehicleRootPhysics {
    PositionalPhysics linear;
    VehicleRotation angular;
    int sleepiness=100;
    bool sleeping()const{return sleepiness<=0;} // PhysicsNode::isSleeping 0x7f9fcc.
    struct Parameters {
        float gravity,gravityModifier,drag,mass,immersion;
        V3 wind,inertiaModifier;
        GeometryBounds bounds;
        uint8_t framesBeforeSleep;
    };
    // Ordinary root. Disabled-object and child-node
    // selection is the caller's responsibility. Pose callbacks preserve the
    // original position -> rotation -> next-frame gravity sequence.
    void update(simd::float3x3,const Parameters&,float seconds,
        const std::function<void(V3)>& setPosition,
        const std::function<void(simd::float3x3)>& setRotation,
        const std::function<std::optional<GeometryBounds>()>& currentBounds={},bool simpleBody=false);
    void engineWake(float rpm,uint8_t framesBeforeSleep);
};
struct VehicleResponse {
    explicit VehicleResponse(uint8_t grip);
    uint8_t grip;
    // The common impulseOn accumulator is identical to the soldier's; its
    // soldier-specific solve and friction methods are never called here.
    SoldierResponse contacts{1};
    float spin=0;
    V3 secondaryCorrection={0,0,0};
    // impulseOn's final dispatch (0x3af28..0x3af6c) snapshots the root's
    // CURRENT positional adjustment. Do not read it lazily during solve: the
    // root may already have solved and cleared that accumulator by then.
    void accumulate(V3 point,V3 velocity,V3 normal,ContactMaterial a,ContactMaterial b,float penetration,
        const VehicleResponse* rootResponse=nullptr);
    V3 springCorrection();
    // Root ProjectileTemplate branch inside solveImpulse, after nonzero
    // positional correction and before applying the acceleration. Two pose
    // writes are observable; the second samples the first write's right axis.
    void orientProjectile(M4,const std::function<void(const M4&)>& setTransform);
    struct Impulse {V3 positionDelta,acceleration;};
    Impulse bodyImpulse(float simulationFps);
    struct Calls {
        std::function<void(V3)> resistance,friction;
        std::function<void(float)> spin;
        std::function<void()> wake;
        bool nodeSleeping=false;
    };
    // Caller supplies meanPoint/node position to the root force methods. This
    // routine preserves resistance -> spin -> feedback -> friction -> wake.
    void friction(float gravity,float simulationFps,int sleepiness,V3 forward,V3 right,
        const GeometryBounds* springBounds,CarEngine*,const Calls&,std::optional<float> differentialRPM=std::nullopt);
};
}
