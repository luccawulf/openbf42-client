// SPDX-License-Identifier: GPL-3.0-or-later
#include "soldier_body_presentation.hpp"
#include "bundle_child_variant.hpp"
#include "collision_transform.hpp"
#include "binary.hpp"
#include "vehicle_model.hpp"
#include "soldier_preview.hpp"
#include <algorithm>
#include <cmath>
#pragma STDC FP_CONTRACT OFF
namespace bf {
SoldierAnimationCommands advanceSoldierBodyClocks(const AnimationStates& states,AnimationInstance& lower,AnimationInstance& upper,
        float seconds,bool firstPerson,bool visualPhase,const AnimationRandom& random,const std::string& item,int& weaponUpperState){
    SoldierAnimationCommands result;
    for(auto* instance:{&lower,&upper}){
        if(instance->current<0)continue;
        const auto& state=states.states.at(instance->current);
        if(!visualPhase&&!state.faceState.empty()){
            const int face=states.find(state.faceState);
            if(face>=0)result.face=face;
        }
        if(weaponUpperState!=upper.current)weaponUpperState=-1;
        if(weaponUpperState!=upper.current&&!state.weaponState.empty()){
            const int weapon=states.find(state.weaponState);
            if(weapon>=0){weaponUpperState=upper.current;result.weapon=weapon;}
        }
        if(!visualPhase&&instance==&upper)upper.synchronizedPhase=lower.phase;
        const unsigned selector=firstPerson?(instance==&lower?58:1):0;
        instance->update(seconds,selector,random,item);
    }
    if(!visualPhase||weaponUpperState==-1||item.empty())result.weapon=-1;
    return result;
}

namespace {
std::pair<float,float> trig(float degrees) {
    const float radians=std::clamp(degrees*.01745329238474369f,-1000.f,1000.f);
    return {float(std::sin(double(radians))),float(std::cos(double(radians)))};
}
M4 xRotation(float degrees) {
    const auto [s,c]=trig(degrees);M4 m=matrix_identity_float4x4;
    m.columns[1].xyz={0,c,s};m.columns[2].xyz={0,-s,c};return m;
}
M4 yRotation(float degrees) {
    const auto [s,c]=trig(degrees);M4 m=matrix_identity_float4x4;
    m.columns[0].xyz={c,0,-s};m.columns[2].xyz={s,0,c};return m;
}
}
float soldierMovementTwistTarget(uint16_t flags) {
    // updateAnimations0xce948..ce9cc; note the asymmetric diagonal values.
    if(!(flags&0xc))return 0;
    if(!(flags&3))return flags&4?-.800000011920929f:.800000011920929f;
    float result=flags&4?-.4000000059604645f:.5f;
    return flags&2?-result:result;
}
float soldierMovementTwistStep(float current,float target,float seconds) {
    demand(std::isfinite(current)&&std::isfinite(target)&&std::isfinite(seconds)&&seconds>=0,
        "Invalid soldier movement twist");
    if(current<target)return std::min(target,std::fma(3.f,seconds,current));
    if(current>target)return std::max(target,std::fma(-3.f,seconds,current));
    return current;
}
M4 soldierBodySkeletonRoot(float height,float twist) {
    demand(std::isfinite(height)&&std::isfinite(twist),"Invalid soldier body root");
    auto root=soldierSkeletonBasis();
    if(twist!=0)root=originalMatrixMultiply(root,yRotation(90.f*twist));
    root.columns[3].y=height;return root; // 0xd2930..d310c.
}
void applySoldierBodyAim(SkeletalPose& pose,int spine,const SoldierLook& look,uint32_t flags,
    std::array<float,2> lyingBounds,float twist) {
    demand(spine>=0&&size_t(spine+5)<pose.bones.size(),"Missing original soldier spine chain");
    for(float value:{look.pitch,look.yaw,look.swayPitch,look.swayYaw,lyingBounds[0],lyingBounds[1],twist})
        demand(std::isfinite(value),"Nonfinite soldier body aim");
    demand(lyingBounds[1]<=lyingBounds[0],"Reversed soldier lying aim bounds");
    // 0xce684..ce6b4: LockFreeLook zeros the primary angles for third person.
    float pitch=flags&4?0:-look.pitch,yaw=flags&4?0:-look.yaw;
    pitch=std::clamp(pitch,flags&0x40?lyingBounds[1]:-20.f,flags&0x40?lyingBounds[0]:20.f);
    if(twist!=0)yaw=-30.f*twist; // 0xd1114; replaces rather than adds look yaw.
    const auto modifier=[&](float x,float y){return originalMatrixMultiply(xRotation(x),yRotation(y));};
    pose.bones[size_t(spine)].postAbsolute=modifier(pitch,yaw);
    pose.bones[size_t(spine+1)].postAbsolute=modifier(pitch,yaw);
    pose.bones[size_t(spine+2)].postAbsolute=modifier(.5f*pitch,yaw);
    pose.bones[size_t(spine+5)].postAbsolute=modifier(-look.swayPitch,-2.f*look.swayYaw);
}
SoldierBodyPose::SoldierBodyPose(Vfs& v,const SoldierVisualDefinition& definition):assets(&v),
    bindPose(decodeSkeleton(v.read(definition.skeleton))),pose(bindPose),
    spine(pose.find("bip01 spine")),height(definition.characterHeight),lyingBounds(definition.lyingLookBounds) {
    demand(spine>=0&&size_t(spine+5)<pose.bones.size(),"Original soldier spine chain unresolved");
}
const BoneAnimation& SoldierBodyPose::animation(const AnimationClip& clip) {
    auto path=canonical(clip.path);if(std::filesystem::path(path).extension()!=".baf")path+=".baf";
    auto i=clips.find(path);if(i==clips.end())i=clips.emplace(path,decodeBoneAnimation(assets->read(path))).first;
    return i->second;
}
void SoldierBodyPose::apply(const AnimationInstance& state,int depth) {
    if(!state.canSample(0))return;
    if(auto previous=state.previousAnimationClip())animation(*previous).apply(pose,state.previousPhase,1.f-state.blend,previous->loop,depth);
    if(auto current=state.activeClip())animation(*current).apply(pose,state.phase,state.blend,current->loop,depth);
}
void SoldierBodyPose::reset(){pose=bindPose;twist=0;}
void SoldierBodyPose::resetForViewChange() {
    pose.removePostAbsoluteTransforms();
    for(size_t n=0;n<pose.bones.size();++n)pose.bones[n].local=bindPose.bones[n].local;
    pose.transform();
}
void SoldierBodyPose::setPelvisDisabled(bool disabled) {
    pose.resetDisabledBoneTree();
    if(disabled)pose.disableBoneTree("bip01 pelvis");
}
bool SoldierBodyPose::applyIk(const std::string& name,const SkeletalPose::IkTarget& target) {
    const int bone=pose.find(name);if(bone<0)return false;
    pose.applyIk(size_t(bone),target.position,target.orientation);return true;
}
void SoldierBodyPose::update(const AnimationInstance& lower,const AnimationInstance& upper,
    const SoldierBodyPoseInput& input,const AnimationInstance* overlay) {
    const int depth=input.coarse?0x10004:-1;
    apply(lower,depth);apply(upper,depth);if(overlay)apply(*overlay,-1);
    if(!input.coarse) {
        twist=soldierMovementTwistStep(twist,soldierMovementTwistTarget(input.supportFlags),input.displaySeconds);
        applySoldierBodyAim(pose,spine,input.look,lower.flags(),lyingBounds,twist);
    }
    // Coarse branch preserves the previous modifiers and twist but omits the
    // twist from its root. Transform receives the SAME encoded depth value.
    pose.transform(soldierBodySkeletonRoot(height,input.coarse?0:twist),depth);
}
std::string soldierVariantName(const SoldierVisualPart& part,unsigned& ordinal) {
    return originalBundleVariantName(part.name,part.randomVariants,ordinal);
}
SoldierBodyVisualModel::SoldierBodyVisualModel(Vfs& v,SoldierVisualDefinition d,
    const AnimationStates& s,unsigned& ordinal):states(&s),definition(std::move(d)),body(v,definition) {
    for(auto& part:definition.parts) {
        if(part.randomVariants) {
            part.name=soldierVariantName(part,ordinal);part.randomVariants=0;
            part=resolveSoldierChildVisual(v,std::move(part));
        }
        if(part.firstPerson!=0||part.mesh.empty())continue;
        for(unsigned axis=0;axis<4;++axis)
            demand(simd::all(part.relative.columns[axis]==matrix_identity_float4x4.columns[axis]),
                "Unrecovered soldier body child transform");
        demand(simd::all(part.scale==V3{1,1,1}),"Unrecovered soldier body geometry scale");
        if(!part.boundBone.empty()&&part.boundBoneCount>0) {
            demand(!face&&part.type=="animatedbundle","Unrecovered multiple bound animated soldier parts");
            demand(body.skeleton().find(part.boundBone)>=0,"Missing soldier head binding");
            face=std::make_unique<AnimatedBundleModel>(v,part);
        }else {
            demand(part.boundBone.empty()&&part.skeleton.empty(),"Unrecovered independent soldier visual part");
            parts.push_back({part,SkinnedMesh(loadVehicleMesh(v,part.mesh),decodeTrackSkin(v.read(part.skin)),body.skeleton())});
        }
    }
}
void SoldierBodyVisualModel::advanceFace(float dt,const AnimationRandom& next) {
    if(!face)return;
    const bool shape=drawn&&(skinNow||!faceShaped);
    if(!faceAnimation){if(shape){face->update(nullptr);faceShaped=true;}return;}
    faceAnimation->checkTransitions(next);
    const bool reset=faceAnimation->current!=faceAnimation->previousState&&
        states->states.at(faceAnimation->current).resetSkeleton;
    faceAnimation->update(dt,0,next,face->definition.name);
    if(reset)face->restoreLocalBindPose();
    if(shape){face->update(*faceAnimation);faceShaped=true;}
}
void SoldierBodyVisualModel::setFaceState(const std::string& name,const AnimationRandom& next) {
    if(!face)return;const auto id=states->find(name);if(id<0)return;
    if(!faceAnimation)faceAnimation.emplace(*states,0);
    if(faceAnimation->setCurrent(id))advanceFace(0,next);
}
void SoldierBodyVisualModel::update(const AnimationInstance& lower,const AnimationInstance& upper,
    const SoldierBodyPoseInput& input,float lodMetric,bool parented,const AnimationRandom& next,
    const AnimationInstance* overlay) {
    updateBody(lower,upper,input,overlay);updateBound(input.displaySeconds,lodMetric,parented,next);
}
void SoldierBodyVisualModel::updateBody(const AnimationInstance& lower,const AnimationInstance& upper,
    const SoldierBodyPoseInput& input,const AnimationInstance* overlay) {
    body.update(lower,upper,input,overlay);
    if(!drawn||(!skinNow&&bends))return; // the skin he had
    skinPending=true;if(!deferSkin)finishSkin();
}
void SoldierBodyVisualModel::finishSkin() {
    if(!skinPending)return;
    skinPending=false;for(auto& p:parts)p.geometry.update(body.skeleton());++bends;
}
void SoldierBodyVisualModel::updateBound(float dt,float lodMetric,bool parented,const AnimationRandom& next) {
    if(face&&soldierVisualPartVisible(face->definition,false,parented,lodMetric)) {
        face->bindSoldierBones(body.skeleton(),size_t(body.skeleton().find(face->definition.boundBone)),
            unsigned(face->definition.boundBoneCount));
        advanceFace(dt,next);
    }
}
RetainedSoldierVisual::RetainedSoldierVisual(SoldierPreview& s,std::unique_ptr<SoldierBodyVisualModel> body,
    std::unique_ptr<SoldierKitVisualModel> attachedKit,std::optional<std::array<uint64_t,3>> serials):soldier(&s),
    resetSerial(s.visualResetSerial()),seatSerial(s.seatAnimationSerial()),ikSerial(s.ikClearSerial()),
    model(std::move(body)),kit(std::move(attachedKit)) {
    demand(s.dead()&&!s.firstPersonAnimation()&&model,"Retained visual requires its original dead soldier/body");
    if(serials){resetSerial=(*serials)[0];seatSerial=(*serials)[1];ikSerial=(*serials)[2];}
    std::weak_ptr<bool> life=alive;
    s.observeBodyVisual([this,life](float dt,const AnimationRandom&){if(!life.expired())sampleBody(dt);});
    s.observeBoundVisual([this,life](float dt,const AnimationRandom& next){
        if(life.expired()||soldier->removed())return;
        model->updateBound(dt,0,soldier->seated(),next);
        if(kit)kit->update(model->body.skeleton());
    });
    s.observeFaceAnimation([this,life](const std::string& state,const AnimationRandom& next){
        if(!life.expired())model->setFaceState(state,next);
    });
    s.rebindProjectileVisualPose([this,life]() -> const SkeletalPose& {
        demand(!life.expired(),"Retained body released before its collision provider");return model->body.skeleton();
    });
}
RetainedSoldierVisual::~RetainedSoldierVisual(){alive.reset();}
void RetainedSoldierVisual::sampleBody(float seconds) {
    if(soldier->removed())return;
    if(resetSerial!=soldier->visualResetSerial()){model->body.resetForViewChange();resetSerial=soldier->visualResetSerial();}
    if(seatSerial!=soldier->seatAnimationSerial()){model->body.setPelvisDisabled(soldier->pelvisAnimationDisabled());seatSerial=soldier->seatAnimationSerial();}
    if(ikSerial!=soldier->ikClearSerial()){model->body.clearAllIk();ikSerial=soldier->ikClearSerial();}
    if(const auto* lower=soldier->lowerAnimation())if(const auto* upper=soldier->upperAnimation())
        model->updateBody(*lower,*upper,{soldier->look(),soldier->state().support.flags,seconds,false},soldier->overlayAnimation());
}

}
