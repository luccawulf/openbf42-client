// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cmath>
#include <algorithm>
#include "vfs.hpp"
#include <simd/simd.h>
#include <functional>
#include <optional>
namespace bf {
struct VehicleModels;
class AnimationInstance;
struct CameraShakeAxis {float amplitude=0,frequency=0;};
// One original 0x44-byte stage, with degree/frequency axes and fade rates.
struct CameraShakeStage {
    bool enabled=false;
    float duration=0,fadeIn=0,fadeOut=0,minFactor=0;
    CameraShakeAxis pitch,yaw,roll,upDown,leftRight,inOut;
    static CameraShakeStage fromProperties(const std::map<std::string,std::vector<float>>&);
};
// How hard a shake kicks: its largest turn, in degrees. Moving the view doesn't count.
// Rumble follows it, so each weapon rumbles as hard as the game's files make it shake.
inline float shakeKick(const CameraShakeStage& stage){
    if(!stage.enabled)return 0;
    return std::max({std::fabs(stage.pitch.amplitude),std::fabs(stage.yaw.amplitude),std::fabs(stage.roll.amplitude)});
}
// The separate firearm catalog remains limited to isolated timed stage zero.
// Skeletal ASM instances consume their retained complete two-stage records.
struct CameraShakeDefinition:CameraShakeStage {std::string name;};
// The oscillator belongs to each ASM instance. Its stage clock is independent
// of skeletal clip phase and advances only at getCameraShakeTransform.
struct CameraShakeClock {
    float time=0,timeLeft=-20,factor=0;
    bool fadingIn=true;
    int stage=0;
    void select(bool changed);
    void reset();
    enum class Result {Applied,Disabled,Expired};
    Result advance(const CameraShakeStage&,float dt,float scale,simd::float4x4&);
};
struct CameraShakeDefinitions {
    std::map<std::string,CameraShakeDefinition> states;
    std::vector<std::string> issues,absentModHooks;
    const CameraShakeDefinition* find(const std::string& name) const;
    static CameraShakeDefinitions load(Vfs&,const std::vector<std::string>& names);
    static CameraShakeDefinitions forVehicles(Vfs&,const VehicleModels&);
    // Same literal include/argument projection, with an injectable reader for
    // small admission-boundary fixtures. Invalid states are omitted separately.
    static CameraShakeDefinitions load(const std::function<std::string(const std::string&)>& read,
        const std::string& root,const std::vector<std::string>& names);
};
class CameraShakeInstance {
    // Owned definition avoids a catalog-lifetime dependency when changing maps.
    std::optional<CameraShakeDefinition> current;
    CameraShakeClock clock;
public:
    // ASM setCurrentState always resets TTL, but a repeated state preserves
    // oscillation phase/fade/stage. Even a different state preserves phase.
    void trigger(const CameraShakeDefinition&);
    void reset();
    simd::float4x4 advance(float dt,float scale=1);
    bool active() const{return current.has_value();}
    std::string stateName() const{return current?current->name:std::string{};}
    float elapsed() const{return clock.time;}
    float remaining() const{return clock.timeLeft;}
    float fadeFactor() const{return clock.factor;}
};
// BFSoldier::updateCameraShake: parented soldiers use explicit recoil alone;
// on foot, lower, explicit and upper are composed in that order.
simd::float4x4 soldierCameraShake(AnimationInstance* lower,CameraShakeInstance& explicitShake,
    AnimationInstance* upper,bool parented,float seconds,float lowerScale);
}
