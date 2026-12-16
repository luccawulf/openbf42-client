// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "object_graph.hpp"
#include "geometry_bounds.hpp"
#include "positional_physics.hpp"
#include "soldier_response.hpp"
#include "soldier_action.hpp"
#include "simulation_timing.hpp"
namespace bf {
// A resolved ordinary root-soldier state, not a constructor or a substitute
// animation state machine. The caller supplies original construction state.
struct RootSoldierFrame {
    ObjectNode& object;
    PositionalPhysics physics;
    SoldierResponse response;
    SoldierSupport support;
    simd::float3 angularVelocity={0,0,0},angularAcceleration={0,0,0},centerOfMass={0,0,0};
    int sleepiness;
    uint32_t checkedStamp=0;
    float underWater=0; // PhysicsNode +0x8c, written by terrain collision.
    RootSoldierFrame(ObjectNode& object,uint8_t grip,int sleepiness):
        object(object),response(grip),sleepiness(sleepiness){}
    // PhysicsNode::isSleeping0x7f9fcc uses cntlzw/rlwnm: both CLZ0
    // (negative) and CLZ32 (zero) rotate1 by0. Positive counters are awake.
    bool sleeping() const {return sleepiness<=0;}
};
struct SoldierNodeParameters {
    float simulationFps,gravity,gravityModifier,drag,mass;
    simd::float3 wind;
    // Byte global mFramesBeforeSafeToSleep, NOT the 32-bit word at that address.
    uint8_t framesBeforeSleep;
    std::optional<GeometryBounds> dragBounds={};
    simd::float3 inertiaModifier={1,1,1};
    unsigned eagleCanopyTicks=0;
};
enum class SoldierFrameStage {Integrated,WorldCollision,ObjectContacts,TerrainContacts,Impulse,Friction};
struct SoldierFrameCalls {
    // GameServer player physics -> world collision -> player collision order.
    // World callback must run the real grid/response phase and return its stamp.
    std::function<uint32_t(float)> worldCollision;
    std::function<void(float)> objectContacts,terrainContacts;
    std::function<void(SoldierFrameStage)> observe;
};
// Resolved non-climbing, non-jump input branch AFTER animation, pose, orientation
// and kit handling. count==0 queues 0.75 * requested speed; the request is then
// copied into ResponsePhysics. It does not set actual positional velocity.
// Caller also owns the earlier angular-speed reset and gravity-modifier write.
void applyRootSoldierLandRequest(RootSoldierFrame&,simd::float3 requestedWorldSpeed);
void applyRootSoldierSwimRequest(RootSoldierFrame&,simd::float3 requestedWorldSpeed);
// Jump branch after soldierJumpAction accepted a nonzero action. Its gate is
// sampled BEFORE animation transitions; requested speed is computed AFTER them.
// Caller owns the same angular reset/gravity write and later input tail.
void applyRootSoldierJumpRequest(RootSoldierFrame&,simd::float3 requestedWorldSpeed,float simulationFps);
// The root node performs positional and rotational integration before the
// collision pass. Geometry and the simple-body flag select drag and inertia.
// Immersion comes from the preceding terrain-water phase.
// The same existing phases exposed for independent world roots. The manager
// gathers every awake root before solving; the player wrapper below retains
// its single-object dispatch and world callback ordering.
void integrateRootSoldierFrame(RootSoldierFrame&,const SoldierNodeParameters&);
void solveRootSoldierResponse(RootSoldierFrame&,const SoldierNodeParameters&,const SoldierFrameCalls& calls={});
// The player's single-object collision phase, after the ONE shared world
// collision phase. Excludes integration and manager advancement.
void collideRootSoldierFrame(RootSoldierFrame&,const SoldierNodeParameters&,uint32_t worldCollisionStamp,const SoldierFrameCalls&);
void advanceRootSoldierFrame(RootSoldierFrame&,const SoldierNodeParameters&,const SoldierFrameCalls&);
}
