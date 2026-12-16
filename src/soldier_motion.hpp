// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <simd/simd.h>
namespace bf {
struct AnimationInput;
struct SoldierStanceBlend {
    unsigned target=0;
    float elapsed=0;
};
// Recovered subset of BFSoldier::handlePlayerInput, not a complete controller.
// Exactly one advance() per original input update; no wall-clock rate assumed.
struct SoldierMotion {
    int forwardState=0, strafeState=0;
    SoldierStanceBlend stance{};
    void advance(float forwardInput,float strafeInput,bool vietnam=false);
    // 0xd77d8..0xd7860: replace only mapped animation axes, using the
    // PREVIOUS signed movement bytes. Call before advance().
    void filterAnimationInput(AnimationInput&) const;
    struct LocalVelocity {float forward,strafe;};
    // pose is the original numeric getPose() result (0..2).
    // These modifiers are supplied by the caller, not inferred from SpeedMod.
    LocalVelocity velocity(unsigned pose=0,bool walk=false,
        float objectForwardScale=1,float animationForwardScale=1,
        float transientScale=1) const;
    // Full 0xd8670..0xd888c path: combine world vectors BEFORE the cap.
    // Forward was cached before input yaw; right is read after input yaw.
    simd::float3 worldVelocity(simd::float3 cachedForward,simd::float3 currentRight,
        unsigned pose=0,bool walk=false,float objectForwardScale=1,
        float animationForwardScale=1,float transientScale=1) const;
    simd::float3 vietnamWorldVelocity(simd::float3 cachedForward,simd::float3 currentRight,
        unsigned pose,bool walk,unsigned priorFlags,float transientScale,float dt);
};
}
