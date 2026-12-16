// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "remote_soldier_pose.hpp"
#include "object_animated_template150.hpp"
#include "remote_actor_world143.hpp"

namespace bf {
// Keep a second presentation skeleton only for the recorded local player.
// Camera changes while paused can then select either pose at the same instant.
// Object ownership, collision, first-person hands and live animation state stay
// exactly as they were when the server events and inputs were processed.
struct RemoteReplayInfantry {
    std::weak_ptr<const SkeletalPose> source;
    SkeletalPose pose;
    float twist=0;

    void sample(RemoteActorWorld143& actors,ObjectNode* node,float seconds){
        auto* owner=node?actors.owner(*node):nullptr;
        auto* life=owner?owner->soldier():nullptr;
        if(!life||!life->firstPerson||!life->visual||!life->stateMachines[0]||!life->stateMachines[1]){
            source.reset();return;
        }
        if(source.lock()!=life->visual){
            source=life->visual;pose=*owner->definition()->soldierSkeleton->skeleton;twist=0;
        }
        sampleRemoteSoldierPose(owner,*life,pose,life->stateMachines[0]->thirdPersonPose(),
            life->stateMachines[1]->thirdPersonPose(),twist,seconds,false);
    }

    // Overrides apply only for this one render traversal. In particular, the
    // inventory and ordinary replicated actors still use their own enabled bits.
    struct Draw {
        std::map<ObjectNode*,bool> visible;
        std::map<ObjectNode*,M4> relative;
        bool enabled(ObjectNode& node)const{
            const auto it=visible.find(&node);
            return it==visible.end()?!(node.flags&1):it->second;
        }
    };
    void prepare(Draw& out,RemoteActorWorld143& actors,ObjectNode& node,V3 displayedPosition)const{
        auto* holder=actors.owner(node);
        auto* life=holder?holder->soldier():nullptr;
        if(!life||!life->firstPerson||!life->visual||source.lock()!=life->visual||node.parent||(node.flags&1))return;
        const auto& data=*holder->definition()->soldierSkeleton;
        const float lod=std::clamp(actors.soldierLodDistance(displayedPosition)/data.lodDistance,0.f,1.f);
        size_t ordinal=0;
        for(auto* part=actors.child(node);part;part=part->sibling,++ordinal){
            if(part==life->parachute){
                if(life->stateBits&0x10)out.visible[part]=true;
                continue;
            }
            if(ordinal>=data.parts.size())continue;
            SoldierVisualPart def;def.firstPerson=data.parts[ordinal].firstPerson;def.lodValue=data.parts[ordinal].lod;
            const bool show=soldierVisualPartVisible(def,false,false,lod);
            out.visible[part]=show;
            if(!show)continue;
            auto* mesh=actors.owner(*part)->geometryInstance();
            if(mesh&&mesh->skinnedMesh&&mesh->boundSkeleton.lock()==life->visual)mesh->skinnedMesh->update(pose);
        }
        auto bind=[&](ObjectNode& part,int bone,int count){
            if(bone<0||!out.enabled(part))return;
            if(count<=0){out.relative[&part]=soldierRigidPartRoot(pose.world.at(size_t(bone)));return;}
            auto* owner=actors.owner(part);
            const auto* skeleton=owner->skeleton();
            auto* mesh=owner->geometryInstance();
            if(!skeleton||!mesh||!mesh->skinnedMesh)return;
            auto child=*skeleton;
            bindAnimatedBundleSoldierBones(child,pose,size_t(bone),unsigned(count));
            child.transform();mesh->skinnedMesh->update(child);
        };
        for(const auto& [part,binding]:life->boundParts)bind(*part,binding.bone,binding.depth);
        for(const auto& worn:life->wornParts){
            out.visible[worn.object]=true;
            bind(*worn.object,worn.bone,worn.copyLinks.value_or(0));
        }
        auto* item=life->field3c8<life->inventory.size()?life->inventory[life->field3c8]:nullptr;
        if(item&&item->parent==&node){
            const auto* owner=actors.owner(*item);
            const auto* model=owner->skeleton();
            const auto& animated=owner->definition()->animated;
            const int hand=pose.find("Bip01 R Hand");
            if(hand>=0&&animated&&animated->useSkeletonPartAsMain&&model&&model->bones.size()>=2)
                out.relative[item]=animatedBundleMainRoot(pose.world.at(size_t(hand)),model->bones[1].local);
        }
    }
};
}
