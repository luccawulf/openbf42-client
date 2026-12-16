// SPDX-License-Identifier: GPL-3.0-or-later
#include "soldier_frame.hpp"
#include "ce_rigid_body.hpp"
#include "binary.hpp"
#include "vehicle_physics.hpp"
#include <cmath>
#pragma STDC FP_CONTRACT OFF
namespace bf {
namespace {
bool finite(simd::float3 v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}
void observe(const SoldierFrameCalls& calls,SoldierFrameStage stage){if(calls.observe)calls.observe(stage);}
void accelerateAtBodyOrigin(RootSoldierFrame& state,V3 force){
    if(simd_all(state.centerOfMass==V3{})){
        state.physics.acceleration+=force;
        return;
    }
    VehicleRotation rotation{state.angularVelocity,state.angularAcceleration,state.centerOfMass};
    rotation.addAcceleration(state.physics,V3{},force);
    state.angularAcceleration=rotation.acceleration;
}
}
void applyRootSoldierLandRequest(RootSoldierFrame& state,simd::float3 speed) {
    demand(!state.object.parent,"Soldier land request requires a root object");
    demand(finite(speed),"Nonfinite soldier movement request");
    // BFSoldier::handlePlayerInput 0xd8b00..0xd8bd4, no-jump branch.
    // The collision count is read BEFORE this frame's collision phase. Do not
    // replace it with grounded, grip flags or the last frame's contact count.
    if(state.response.count==0)accelerateAtBodyOrigin(state,speed*0.75f);
    // 0xd9014..0xd9028 -> ResponsePhysics::setSurfacePositionalSpeed.
    state.response.surfaceSpeed=speed;
}
void applyRootSoldierJumpRequest(RootSoldierFrame& state,simd::float3 speed,float fps) {
    demand(!state.object.parent,"Soldier jump requires a root object");
    auto acceleration=soldierJumpAcceleration(speed,state.support.normal,fps);
    accelerateAtBodyOrigin(state,acceleration);
    // 0xd8ad0..0xd8af8, then 0xd9014..0xd9028. Preserve signed zero and
    // preceding force accumulators; the no-jump 0.75 branch is not run.
    state.response.surfaceSpeed=speed*0.0f;
}
void applyRootSoldierSwimRequest(RootSoldierFrame& state,simd::float3 speed) {
    demand(!state.object.parent&&finite(speed),"Invalid root swimming request");
    // handlePlayerInput 0xd8e0c..0xd8ec4. IN ADDITION to the ordinary no-jump
    // force, using the flags captured before this input's state transitions.
    accelerateAtBodyOrigin(state,speed*5.0f);
}
void integrateRootSoldierFrame(RootSoldierFrame& state,const SoldierNodeParameters& p) {
    demand(!state.object.parent&&(state.object.flags&ObjectNode::rootFlag),"Unresolved soldier root hierarchy");
    demand(std::isfinite(p.simulationFps)&&p.simulationFps>0&&std::isfinite(p.gravity)&&
        std::isfinite(p.gravityModifier)&&std::isfinite(p.drag)&&std::isfinite(p.mass)&&p.mass>0&&finite(p.wind),"Invalid resolved soldier node parameters");
    const float dt=1.0f/p.simulationFps;
    if(!(state.object.flags&1)) {
        // Root BFSoldier skips automatic sleep-count decay at 0x360a8..0x360e0.
        // The explicit sleep state still gates integration at 0x3624c..0x3626c.
        if(state.sleeping()) {
            state.physics.velocity=state.physics.acceleration=state.physics.friction={0,0,0};
            state.angularVelocity=state.angularAcceleration={0,0,0};
            state.physics.finishRotationalFriction(); // 0x362a4..0x362f4.
        } else if(p.eagleCanopyTicks){
            // CE 412810 selects the attached aparach project and discards the
            // movement axis. 4143f9 supplies forward thrust and axial/lateral
            // drag. The original solver integrates each 36.4 Hz tick separately.
            using Body=ce::RigidBodySolver;
            constexpr float rate=36.4f,velocityScale=Body::scale*rate;
            const auto pose=state.object.worldTransform();
            Body::Part body{};
            body.basis={pose.columns[0].xyz,pose.columns[1].xyz,pose.columns[2].xyz};
            body.speed=state.physics.velocity/velocityScale;
            // The host queues one gravity sample for the following frame.
            // Carry external collision impulses across the clock boundary.
            auto external=state.physics.acceleration+state.physics.friction;
            external.y-=p.gravity*p.gravityModifier;
            body.speed+=external*(dt/velocityScale);
            for(unsigned i=0;i<p.eagleCanopyTicks;++i){
                body.acceleration={body.basis.columns[2].x*.15f,-Body::gravity*.25f,body.basis.columns[2].z*.15f};
                Body::drag(body,.01f,.05f);
                body.position+=body.speed+.5f*body.acceleration;
                body.speed+=body.acceleration;
            }
            state.physics.position=pose.columns[3].xyz+body.position*Body::scale;
            state.object.setPhysicsPosition(state.physics.position);
            state.physics.velocity=body.speed*velocityScale;
            state.physics.acceleration={0,p.gravity*p.gravityModifier,0};
            state.physics.friction={0,0,0};state.physics.finishRotationalFriction();
        } else {
            state.physics.position=state.object.worldPosition();
            VehicleRotation rotation{state.angularVelocity,state.angularAcceleration,state.centerOfMass};
            const bool simple=state.object.flags&0x04000000;
            if(p.drag>0) {
                if(simple)state.physics.applySimpleDrag(p.wind,.1f,1,p.drag,p.mass);
                else if(p.dragBounds){
                    const auto& matrix=state.object.worldTransform();
                    simd::float3x3 basis{matrix.columns[0].xyz,matrix.columns[1].xyz,matrix.columns[2].xyz};
                    state.physics.applyAdvancedDrag(p.wind,basis,
                        p.dragBounds->minimum,p.dragBounds->maximum,state.underWater,p.drag,p.mass);
                    if(simd_any(rotation.velocity!=V3{}))rotation.applyDrag(basis,*p.dragBounds,state.underWater,p.drag,p.mass);
                }
            }
            state.physics.updatePosition(dt,[&](auto position){state.object.setPhysicsPosition(position);});
            state.physics.position=state.object.worldPosition();
            // PhysicsNode runs rotation after the positional write, even on
            // a BFSoldier. Ordinary on-foot input usually clears angular speed.
            if(simd_any(rotation.velocity!=V3{})||simd_any(rotation.acceleration!=V3{})||simd_any(state.physics.rotationalFriction!=V3{})){
                const auto& matrix=state.object.worldTransform();
                const auto result=rotation.integrate(state.physics,{matrix.columns[0].xyz,matrix.columns[1].xyz,matrix.columns[2].xyz},
                    simple?std::nullopt:p.dragBounds,p.inertiaModifier,dt);
                state.angularVelocity=rotation.velocity;
                state.angularAcceleration=rotation.acceleration;
                if(rotation.rotatesPose()){
                    for(unsigned i=0;i<3;++i)state.object.world.columns[i].xyz=result.columns[i];
                    state.object.updatePoseFlags(0x00500020);
                }
            }else state.physics.finishRotationalFriction();
            state.physics.queueGravity(p.gravity,p.gravityModifier);
        }
    }
 }
namespace {
SingleObjectResponseCalls rootSoldierResponseCalls(RootSoldierFrame& state,const SoldierNodeParameters& p,const SoldierFrameCalls& calls) {
    SingleObjectResponseCalls responseCalls;
    responseCalls.setCollisionChecked=[&](uint32_t value){state.checkedStamp=value;};
    responseCalls.isSleeping=[&]{return state.sleeping();};
    responseCalls.objectContacts=[&](float step){observe(calls,SoldierFrameStage::ObjectContacts);calls.objectContacts(step);};
    responseCalls.terrainContacts=[&](float step){observe(calls,SoldierFrameStage::TerrainContacts);calls.terrainContacts(step);};
    responseCalls.solveImpulse=[&] {
        observe(calls,SoldierFrameStage::Impulse);
        state.response.solveRootSoldierImpulse(p.simulationFps,[&](auto delta) {
            // Solve uses a fresh object position, including contact-callback writes.
            state.object.setPhysicsPosition(state.object.worldPosition()+delta);
            state.physics.position=state.object.worldPosition();
        },[&](auto acceleration){accelerateAtBodyOrigin(state,acceleration);});
    };
    responseCalls.addFriction=[&] {
        observe(calls,SoldierFrameStage::Friction);
        SoldierResponse::FrictionCalls apply;
        apply.friction=[&](auto acceleration) {
            state.physics.position=state.object.worldPosition();
            state.physics.addFriction(state.physics.position,acceleration);
        };
        apply.resistance=[&](auto acceleration){state.physics.acceleration+=acceleration;};
        apply.wake=[&]{state.sleepiness=p.framesBeforeSleep;};
        state.response.frictionResponse(p.gravity,p.simulationFps,state.sleepiness,apply);
    };
    return responseCalls;
}
}
void solveRootSoldierResponse(RootSoldierFrame& state,const SoldierNodeParameters& p,const SoldierFrameCalls& calls) {
    if((state.object.flags&1)||!(state.object.flags&0x200))return;
    auto response=rootSoldierResponseCalls(state,p,calls);
    response.solveImpulse();response.addFriction();
}
void advanceRootSoldierFrame(RootSoldierFrame& state,const SoldierNodeParameters& p,const SoldierFrameCalls& calls) {
    demand(bool(calls.worldCollision)&&bool(calls.objectContacts)&&bool(calls.terrainContacts),"Incomplete soldier frame providers");
    integrateRootSoldierFrame(state,p);
    observe(calls,SoldierFrameStage::Integrated);
    const float dt=1.f/p.simulationFps;
    const uint32_t stamp=calls.worldCollision(dt);
    observe(calls,SoldierFrameStage::WorldCollision);
    collideRootSoldierFrame(state,p,stamp,calls);
}
void collideRootSoldierFrame(RootSoldierFrame& state,const SoldierNodeParameters& p,uint32_t stamp,const SoldierFrameCalls& calls) {
    demand(bool(calls.objectContacts)&&bool(calls.terrainContacts),"Incomplete player collision providers");
    auto response=rootSoldierResponseCalls(state,p,calls);
    dispatchSingleObjectResponse({state.object.flags,true,true},1.f/p.simulationFps,stamp,response);
}
}
