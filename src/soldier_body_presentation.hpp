// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "soldier_model.hpp"
#include "soldier_look.hpp"
#include "animated_bundle_model.hpp"
#include "soldier_kit_model.hpp"
namespace bf {
struct SoldierAnimationCommands {
    int face=-1,weapon=-1;
};
SoldierAnimationCommands advanceSoldierBodyClocks(const AnimationStates&,AnimationInstance& lower,AnimationInstance& upper,
    float seconds,bool firstPerson,bool visualPhase,const AnimationRandom&,const std::string& item,int& weaponUpperState);
// BFSoldier +3f6 direction bits after its input tail. These are the original
// filtered movement signs, not arbitrary UI key presses or measured velocity.
float soldierMovementTwistTarget(uint16_t supportFlags);
float soldierMovementTwistStep(float current,float target,float displaySeconds);
// The returned skeleton root is local to the soldier object. The renderer
// composes the soldier/vehicle hierarchy separately.
M4 soldierBodySkeletonRoot(float characterHeight,float movementTwist);
void applySoldierBodyAim(SkeletalPose&,int spine,const SoldierLook&,uint32_t lowerFlags,
    std::array<float,2> lyingBounds,float movementTwist);
struct SoldierBodyPoseInput {
    SoldierLook look;
    uint16_t supportFlags=0;
    float displaySeconds=0;
    // Original +24c >100 branch uses0x10004, otherwise -1. Its upstream
    // visibility metric must be recovered before the viewer enables this LOD.
    bool coarse=false;
};
// Third-person visual skeleton only: does not advance ASM clocks, create
// independent face/overlay instances, choose heads, or change collision bones.
// Caller supplies instances already updated with the original third-person
// clip selector0 and invokes this once per visual frame.
class SoldierBodyPose {
    Vfs* assets;
    SkeletalPose bindPose,pose;
    std::map<std::string,BoneAnimation> clips;
    int spine=-1;
    float twist=0;
    float height=0;
    std::array<float,2> lyingBounds;
    const BoneAnimation& animation(const AnimationClip&);
    void apply(const AnimationInstance&,int depth);
public:
    SoldierBodyPose(Vfs&,const SoldierVisualDefinition&);
    void update(const AnimationInstance& lower,const AnimationInstance& upper,
        const SoldierBodyPoseInput&,const AnimationInstance* overlay=nullptr);
    void reset();
    // setFirstPerson restores local bind matrices and removes modifiers,
    // preserving twist and disabled subtree state.
    void resetForViewChange();
    void setPelvisDisabled(bool);
    // AnimatedBundle::updateIk supplies soldier-object-local targets before
    // this body's next transform. Missing named bones are ignored originally.
    bool applyIk(const std::string& bone,const SkeletalPose::IkTarget&);
    void clearAllIk(){pose.clearAllIk();}
    const SkeletalPose& skeleton() const{return pose;}
    float movementTwist() const{return twist;}
};
// BundleTemplate::addBundleChilds0x19697c uses one cyclic global ordinal,
// despite the property's "random" name. Only actual object construction calls
// this function; asset preload must not consume the sequence.
std::string soldierVariantName(const SoldierVisualPart&,unsigned& globalOrdinal);
class SoldierBodyVisualModel {
    const AnimationStates* states;
    std::optional<AnimationInstance> faceAnimation;
    bool faceShaped=false;
    void advanceFace(float,const AnimationRandom&);
public:
    SoldierVisualDefinition definition;
    SoldierBodyPose body;
    std::vector<SoldierSkinnedPart> parts;
    std::unique_ptr<AnimatedBundleModel> face;
    // Whoever paints says whether he can be seen. The skeleton, which bullets meet, moves either way; only the skin
    // over it, two thirds of the work with 63 bots, waits until it is looked at.
    mutable bool drawn=true;
    // 0.28.1: and when the skin is bent: smaller on the screen, every second, fourth or eighth frame
    // (soldier_skin_pace.hpp); and whether by finishSkin, maybe on another core, after every soldier's skeleton has moved.
    // A skin never bent yet is bent at once. `bends` counts the bendings, for whoever copies the skin to the GPU.
    mutable bool skinNow=true,deferSkin=false;
    bool skinPending=false;
    unsigned bends=0;
    void finishSkin();
    SoldierBodyVisualModel(Vfs&,SoldierVisualDefinition,const AnimationStates&,unsigned& globalVariantOrdinal);
    void setFaceState(const std::string&,const AnimationRandom&);
    void updateBody(const AnimationInstance&,const AnimationInstance&,
        const SoldierBodyPoseInput&,const AnimationInstance* overlay=nullptr);
    void updateBound(float displaySeconds,float lodMetric,bool parented,const AnimationRandom&);
    void update(const AnimationInstance& lower,const AnimationInstance& upper,
        const SoldierBodyPoseInput&,float lodMetric,bool parented,const AnimationRandom&,
        const AnimationInstance* overlay=nullptr);
    const AnimationInstance* faceState() const{return faceAnimation?&*faceAnimation:nullptr;}
};
class SoldierPreview;
// Stable CPU presentation owner for a retained real soldier. Move the existing
// body/head here; construction never chooses another head, resets a clock or
// samples a replacement pose. Optional KitParts are only for an actually still
// attached kit. Dropped-kit/disabled item ownership stays with SoldierKitWorld.
class RetainedSoldierVisual {
    SoldierPreview* soldier;
    std::shared_ptr<bool> alive=std::make_shared<bool>(true);
    uint64_t resetSerial,seatSerial,ikSerial;
    void sampleBody(float);
public:
    std::unique_ptr<SoldierBodyVisualModel> model;
    std::unique_ptr<SoldierKitVisualModel> kit;
    RetainedSoldierVisual(SoldierPreview&,std::unique_ptr<SoldierBodyVisualModel>,
        std::unique_ptr<SoldierKitVisualModel> attachedKit={},
        std::optional<std::array<uint64_t,3>> consumedSerials={});
    RetainedSoldierVisual(const RetainedSoldierVisual&)=delete;
    ~RetainedSoldierVisual();
};

}
