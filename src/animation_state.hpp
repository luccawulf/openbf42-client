// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "camera_shake.hpp"
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>
namespace bf {
struct AnimationInput {
    std::array<float,55> values{};
    uint64_t present=0;
    void set(unsigned index,float value);
    float get(unsigned index) const;
};
struct AnimationCondition {unsigned input;float minimum,maximum;};
struct AnimationTransition {std::vector<AnimationCondition> conditions;int target;};
struct AnimationClip {std::string path;float speed;bool loop;bool present=true;};
struct AnimationState {
    std::string name;
    int sound=-1;
    std::string faceState; // Authored setOtherState; skeletal face rendering is separate.
    uint32_t flags=0;
    std::array<float,3> movement={1,1,1};
    float morph=5;
    bool resetSkeleton=false,randomizeLoop=false,itemTransition=false;
    std::vector<AnimationClip> clips;
    std::vector<AnimationTransition> transitions;
    std::vector<int> idleStates;
    // -1 return means self. -2 done means no completion transition.
    // 65535 is the original _POSE_ sentinel for the instance's default state.
    int returnState=-1,doneState=-2;
    std::string weaponState;
    std::vector<int> randomStates;
    // Authored setters retained by stage/property; the separate display-camera
    // clock consumes these without changing the skeletal animation phase.
    std::array<std::map<std::string,std::vector<float>>,2> cameraShake;
};
// Resolved plain states and item-suffix transitions. Random-state lists,
// skeleton application and event dispatch are separate dependencies.
struct AnimationStates {
    std::vector<AnimationState> states;
    bool caseInsensitiveNames=false;
    bool vietnamSoldierPhysics=false;
    int find(const std::string&) const;
    void validate() const;
};
using AnimationRandom=std::function<uint32_t()>;
// Original libc rand arithmetic (0x798b3c). The caller owns the seed and global
// draw order; using a private stream is an explicit fixture, not a game startup.
struct AnimationRandomStream {
    uint32_t seed;
    uint32_t next(){seed=seed*1103515245u+12345u;return (seed>>16)&0x7fffu;}
};
class AnimationInstance {
    const AnimationStates* definitions;
    CameraShakeClock shake;
    struct ClipRef {int state;unsigned index;};
    std::optional<ClipRef> active,previousClip;
    const AnimationClip& clip(ClipRef) const;
    void updateImpl(float,unsigned,const AnimationRandom&,const std::optional<std::string>&,size_t);
public:
    int current=-2,previousState=-1,defaultState=0;
    float speed=1,phase=0,previousPhase=0,synchronizedPhase=0,blend=0,idleTime=1000;
    bool firePressed=false;
    explicit AnimationInstance(const AnimationStates&); // Unselected instance created by AnimatedBundle.
    explicit AnimationInstance(const AnimationStates&,int defaultState);
    void reset(int state);
    bool setCurrent(int state);
    bool cameraShakeTransform(simd::float4x4&,float seconds,float scale=1);
    const CameraShakeClock& cameraShakeClock() const{return shake;}
    int sound() const;
    uint32_t flags() const;
    const std::string& name() const;
    // Retail +0x2c is the animation-info reference; its BAF pointer can be
    // null for an authored first-person-only state's third-person slot.
    bool hasActiveClipReference() const {return active.has_value();}
    // updateAnimations0x3a8a1c checks the CURRENT state's clip count even
    // though sampling uses the retained active/previous references.
    bool canSample(unsigned selector) const;
    const AnimationClip* activeClip() const;
    const AnimationClip* previousAnimationClip() const;
    AnimationInstance thirdPersonPose() const;
    std::optional<std::array<float,3>> checkTransitions(const AnimationInput&,const AnimationRandom&);
    // AnimatedBundle visual clock: return/idle transitions only, with no
    // PlayerInput condition evaluation (original overload0x3a9b54).
    void checkTransitions(const AnimationRandom&);
    // Caller supplies the ORIGINAL clock site and animation index. Index 58
    // selects entry 0 for a one-clip state, otherwise entry 1, on selection.
    void update(float dt,unsigned animationIndex,const AnimationRandom&,const std::optional<std::string>& item={});
};
}
