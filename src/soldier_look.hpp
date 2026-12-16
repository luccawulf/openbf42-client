// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "animation_state.hpp"
#include <simd/simd.h>
#include <cmath>
#include <optional>
#include <string>
namespace bf {
struct SoldierLookLimits {
    float left,right,up,down;
    // Raw template units: setters do not convert degrees or apply prone limits.
    static SoldierLookLimits load(const std::string&);
};
// SeatObjectTemplate constructor defaults and its literal console properties.
// The non-SeatObject parent branch uses these same fixed multipliers.
struct SoldierSeatLook {
    float left=.6f,right=.6f,head=.6f,up=.4f,down=.4f;
    std::optional<float> passengerLeft,passengerRight,passengerUp,passengerDown;
    static SoldierSeatLook load(const std::map<std::string,std::string>&);
    SoldierLookLimits limits(const SoldierLookLimits&) const;
    float headLimit() const {return 30.f*head;}
};
struct SoldierMouseSettings {
    float sensitivity;bool invert;
    static SoldierMouseSettings load(const std::string&);
};
struct SoldierLook {
    float pitch=0,yaw=0,swayPitch=0,swayYaw=0;
    // handlePlayerInput before checkTransitions. Returns the body-turn request;
    // may clear mapped mouse-X animation input while the head stays in range.
    float beforeTransitions(float mouseX,float forward,float strafe,float fire,
        float dt,float fps,const SoldierLookLimits&,AnimationInput&,float headLimit=30);
    // After lower movement scales are applied; before momentum and velocity.
    simd::float3x3 afterTransitions(simd::float3x3 body,float turn,float mouseY,
        float forward,float strafe,float fire,float dt,float fps,const SoldierLookLimits&,float headLimit=30);
    simd::float4x4 cameraRelative(simd::float3 offset) const;
};
// Current-up-axis yaw, through the retail orthonormal-basis matrix construction.
simd::float3x3 originalSoldierYaw(simd::float3x3,float degrees);
simd::float3x3 originalRotateAboutAxis(simd::float3x3,simd::float3 axis,float degrees);
simd::float3x3 originalFreeCameraLook(simd::float3x3 basis,float yawDegrees,float pitchDegrees);
// MouseDevice::update and Controls::setMouse arithmetic. Device deltas/timing
// are supplied by the host adapter; this is not a port of Carbon event polling.
float soldierMouseAxis(float delta,float seconds,float sensitivity,bool invert=false);
// The degrees one look count turns a soldier: soldierMouseAxis over the 1/30 s input sample, one
// simulation step, then SoldierLook's 3 degrees a unit sideways and 2.5 up and down. For gyro aiming.
// soldierMouseAxis(1,1/30,s) is .001*(5s+.1)*30; a look step multiplies by dt and fps, which cancel.
struct LookDegrees {float yaw=0,pitch=0;};
inline LookDegrees soldierLookDegreesPerCount(float sensitivity){
    const float unit=.001f*std::fma(5.0f,sensitivity,.1f)*30;
    return {3*unit,2.5f*unit};
}
float sanitizeSoldierLookAxis(float);
}
