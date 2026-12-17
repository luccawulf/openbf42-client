// SPDX-License-Identifier: GPL-3.0-or-later
#include "animation_state.hpp"
#include "binary.hpp"
#include <unordered_set>
#include <cmath>
#pragma STDC FP_CONTRACT OFF
namespace bf {
namespace {
uint32_t random(const AnimationRandom& next){demand(bool(next),"Missing original animation random provider");auto value=next();demand(value<=0x7fffffffu,"Invalid animation random value");return value;}
}
void AnimationInput::set(unsigned i,float v){demand(i<55&&std::isfinite(v),"Invalid animation input");values[i]=v;present|=uint64_t(1)<<i;}
float AnimationInput::get(unsigned i) const {
    if(i>=55||!(present&(uint64_t(1)<<i)))return 0;
    demand(std::isfinite(values[i]),"Nonfinite animation input");return values[i];
}
int AnimationStates::find(const std::string& name) const {
    auto lower=[](unsigned char c){return c>='A'&&c<='Z'?unsigned(c+'a'-'A'):unsigned(c);};
    for(size_t i=0;i<states.size();++i) {
        const auto& candidate=states[i].name;
        if(!caseInsensitiveNames){if(candidate==name)return int(i);}
        else if(candidate.size()==name.size()&&std::equal(candidate.begin(),candidate.end(),name.begin(),
            [&](char a,char b){return lower(uint8_t(a))==lower(uint8_t(b));}))return int(i);
    }
    return -1;
}
void AnimationStates::validate() const {
    demand(!states.empty()&&states.size()<65535,"Invalid animation state count");
    auto target=[&](int id){return id<0||id==65535||size_t(id)<states.size();};
    // Every soldier who appears comes by here, and Vietnam has thousands of states: one pass, not one for each.
    std::unordered_set<std::string> names;names.reserve(states.size());
    for(size_t i=0;i<states.size();++i) {
        const auto& s=states[i];auto name=s.name;if(caseInsensitiveNames)for(char& c:name)if(c>='A'&&c<='Z')c=char(c+'a'-'A');
        demand(names.insert(std::move(name)).second,"Duplicate animation state");
        demand(std::isfinite(s.morph)&&s.clips.size()<=2&&target(s.returnState)&&target(s.doneState),"Invalid resolved animation state");
        for(auto x:s.movement)demand(std::isfinite(x),"Invalid animation movement scale");
        for(const auto& c:s.clips)demand(std::isfinite(c.speed),"Invalid animation clip speed");
        for(auto id:s.idleStates)demand(id==-1||(id>=0&&size_t(id)<states.size()),"Invalid animation idle state");
        for(auto id:s.randomStates)demand(id==-1||(id>=0&&size_t(id)<states.size()),"Invalid random animation state");
        for(const auto& t:s.transitions) {
            demand(target(t.target)&&t.conditions.size()<=2,"Invalid animation transition");
            for(const auto& c:t.conditions)demand(std::isfinite(c.minimum)&&std::isfinite(c.maximum),"Invalid animation condition");
        }
    }
}
AnimationInstance::AnimationInstance(const AnimationStates& states):definitions(&states){states.validate();}
AnimationInstance::AnimationInstance(const AnimationStates& states,int initial):AnimationInstance(states){reset(initial);}
const AnimationClip& AnimationInstance::clip(ClipRef ref) const {return definitions->states.at(ref.state).clips.at(ref.index);}
void AnimationInstance::reset(int state) {
    demand(state>=0&&size_t(state)<definitions->states.size(),"Invalid default animation state");
    shake.reset();
    current=defaultState=state;previousState=-1;firePressed=false;idleTime=1000;active.reset();previousClip.reset();phase=0;
    // speed and synchronizedPhase are not reset by the retail reset function.
}
bool AnimationInstance::setCurrent(int state) {
    demand(state>=0&&size_t(state)<definitions->states.size(),"Unresolved animation target");
    shake.select(state!=current);
    if(state==current)return false;
    current=state;idleTime=1000;
    if(!previousClip){previousClip=active;previousPhase=phase;}
    active.reset();return true;
}
bool AnimationInstance::cameraShakeTransform(simd::float4x4& result,float dt,float scale){
    demand(std::isfinite(dt)&&dt>=0&&std::isfinite(scale),"Invalid animation camera shake clock/scale");
    result=matrix_identity_float4x4;
    if(current<=0||shake.stage<0)return false;
    const auto& state=definitions->states.at(current);
    // Retail has exactly two records. A mod advancing past stage one has an
    // unresolved out-of-range read; refuse that case rather than invent it.
    demand(size_t(shake.stage)<state.cameraShake.size(),"Animation shake advanced beyond the two original stages");
    auto status=shake.advance(CameraShakeStage::fromProperties(state.cameraShake[size_t(shake.stage)]),dt,scale,result);
    if(status==CameraShakeClock::Result::Applied)return true;
    if(status==CameraShakeClock::Result::Expired||
       (state.randomStates.empty()&&state.clips.empty()&&state.returnState==-1&&!state.itemTransition))reset(0);
    return false;
}
int AnimationInstance::sound() const {return current>=0?std::max(0,definitions->states.at(current).sound):0;}
uint32_t AnimationInstance::flags() const {return current>=0?definitions->states.at(current).flags:0;}
const std::string& AnimationInstance::name() const {return definitions->states.at(current).name;}
bool AnimationInstance::canSample(unsigned selector) const {
    return current>=0&&size_t(current)<definitions->states.size()&&active&&
        selector<definitions->states[size_t(current)].clips.size();
}
const AnimationClip* AnimationInstance::activeClip() const {return active&&clip(*active).present?&clip(*active):nullptr;}
const AnimationClip* AnimationInstance::previousAnimationClip() const {return previousClip&&clip(*previousClip).present?&clip(*previousClip):nullptr;}
AnimationInstance AnimationInstance::thirdPersonPose() const {
    auto pose=*this;
    // First- and third-person tracks share the state clock. Leave the live
    // references untouched while sampling the body for a replay spectator.
    if(pose.active)pose.active->index=0;
    if(pose.previousClip)pose.previousClip->index=0;
    return pose;
}
std::optional<std::array<float,3>> AnimationInstance::checkTransitions(const AnimationInput& input,const AnimationRandom& next) {
    std::optional<std::array<float,3>> movement;
    for(size_t depth=0;depth<=definitions->states.size();++depth) {
        if(current<0)return movement;
        const auto& s=definitions->states.at(current);if(s.resetSkeleton)return movement;
        if(current!=previousState)idleTime=1000;
        if(active&&!clip(*active).loop) {
            bool fireTransition=false;
            for(const auto& t:s.transitions)for(const auto& c:t.conditions)if(c.input==8)fireTransition=true;
            if(fireTransition) {
                bool pressed=input.get(8)>0;
                if(!firePressed&&pressed)phase=clip(*active).speed>=0?0:1;
                firePressed=pressed;
            }
        }
        movement=s.movement;
        int target=s.returnState==-1?current:s.returnState;
        if(idleTime<0&&target==current&&!s.idleStates.empty())target=s.idleStates.at(random(next)%s.idleStates.size());
        for(const auto& t:s.transitions) {
            if(t.target<0||t.conditions.empty())continue;
            bool match=true;for(const auto& c:t.conditions){float value=input.get(c.input);if(!(value>=c.minimum&&value<=c.maximum)){match=false;break;}}
            if(match){target=t.target;break;}
        }
        if(target==65535)target=defaultState;
        if(target<0||target==current)return movement;
        setCurrent(target); // The original recursively checks the SAME input.
    }
    throw std::runtime_error("Cyclic animation input transitions"); // Native data safeguard.
}
void AnimationInstance::checkTransitions(const AnimationRandom& next) {
    if(current<0)return;
    const auto& state=definitions->states.at(current);
    if(current!=previousState)idleTime=1000;
    int target=state.returnState==-1?current:state.returnState;
    if(idleTime<0&&target==current&&!state.idleStates.empty())
        target=state.idleStates.at(random(next)%state.idleStates.size());
    if(target>=0&&target!=current)setCurrent(target);
}
void AnimationInstance::update(float dt,unsigned index,const AnimationRandom& next,const std::optional<std::string>& item) {
    demand(std::isfinite(dt)&&dt>=0&&std::isfinite(speed)&&std::isfinite(synchronizedPhase),"Invalid animation clock");
    updateImpl(dt,index,next,item,0);
}
void AnimationInstance::updateImpl(float dt,unsigned index,const AnimationRandom& next,const std::optional<std::string>& item,size_t depth) {
    demand(depth<=definitions->states.size(),"Cyclic animation completion transitions");
    if(current<0)return;
    const auto& s=definitions->states.at(current);
    if(current==previousState&&s.resetSkeleton)return;
    if(current!=previousState||!active) {
        previousState=current;idleTime=4.0f+float(random(next)&3);
        if(index==58)index=s.clips.size()==1?0:1;
        if(index>=s.clips.size()){active.reset();previousClip.reset();phase=100;}
        else {
            active=ClipRef{current,index};if(previousClip)previousClip.reset();
            blend=s.morph>1000?1:0;
            const auto& c=clip(*active);
            if(c.loop) {
                if(s.randomizeLoop)phase=float(random(next)&255)/255.0f;
                else if(synchronizedPhase>0)phase=synchronizedPhase;
            } else phase=c.speed>=0?0:1;
        }
    } else {
        float increment=dt*clip(*active).speed;phase=std::fma(speed,increment,phase);
        blend=std::fma(dt,s.morph,blend);
        if(blend>=1){blend=1;previousClip.reset();}
        else if(previousClip)previousPhase=std::fma(dt,clip(*previousClip).speed,previousPhase);
    }
    idleTime-=dt;
    int target=-1;
    if(s.doneState>=0) {if(phase>1||phase<0)target=s.doneState;}
    else if(s.itemTransition) {
        demand(item.has_value(),"Missing animation item provider");
        target=definitions->find(s.name+*item);
        if(target<0)target=defaultState; // AnimationState::update returns -2.
    }
    else if(!s.randomStates.empty())target=s.randomStates.at(random(next)%s.randomStates.size());
    if(target==65535)target=defaultState;
    if(target>=0&&target!=current) {
        setCurrent(target);
        if(target!=defaultState)updateImpl(dt,index,next,item,depth+1);
    }
}
}
