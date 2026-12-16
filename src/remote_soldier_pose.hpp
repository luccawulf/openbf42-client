// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "object_simple_owner136.hpp"
#include "object_soldier151.hpp"
#include "soldier_body_presentation.hpp"

namespace bf {
// Both replicated soldiers and the recorded local player use the authored
// exterior tracks. Sampling does not advance input, animation clocks or RNG.
inline void sampleRemoteSoldierPose(const ObjectSimpleOwner136* object,const ObjectSoldierLife151& soldier,
        SkeletalPose& pose,const AnimationInstance& lower,const AnimationInstance& upper,
        float& twist,float seconds,bool coarse){
    const auto& data=*object->definition()->soldierSkeleton;
    const int depth=coarse?0x10004:-1;
    for(const auto* state:{&lower,&upper})if(state->canSample(0)){
        if(const auto* previous=state->previousAnimationClip())object->animationClip(previous->path).apply(
            pose,state->previousPhase,1.f-state->blend,previous->loop,depth);
        if(const auto* active=state->activeClip())object->animationClip(active->path).apply(
            pose,state->phase,state->blend,active->loop,depth);
    }
    if(!coarse){
        twist=soldierMovementTwistStep(twist,soldierMovementTwistTarget(soldier.stateBits),seconds);
        const int spine=pose.find("Bip01 Spine");
        if(spine>=0&&size_t(spine+5)<pose.bones.size()&&data.liePointAngles){
            const auto bounds=*data.liePointAngles;
            applySoldierBodyAim(pose,spine,{soldier.verticalLook,soldier.horizontalLook},lower.flags(),
                {bounds.x,bounds.y},twist);
        }
    }
    pose.transform(soldierBodySkeletonRoot(data.characterHeight,coarse?0:twist),depth);
}
}
