// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "object_template_registry.hpp"
#include "soldier_skeleton_collision.hpp"
#include "object_pco_owner143.hpp"
#include "scenery_geometry.hpp"
#include "soldier_action.hpp"
#include "soldier_motion.hpp"
#include "soldier_recovery.hpp"
#include "vehicle_seat.hpp"
namespace bf {
bool applyOriginalSoldierProperty151(ObjectTemplateDeclaration&,const std::string&,const AiStartupCommand&,
    std::map<std::string,std::string>&,const std::function<std::shared_ptr<const AnimationStates>()>&);
struct ObjectSoldierLife151 {
    std::shared_ptr<SkeletalPose> visual,collision;
    std::array<std::optional<AnimationInstance>,2> stateMachines;
    std::optional<AnimationInstance> explicitCameraShake;
    std::array<int,4> cameraShakeStates={-1,-1,-1,-1};
    simd::float4x4 cameraShakeTransform=matrix_identity_float4x4;
    void updateMountedCameraShake(int trigger,bool disabled,float seconds);
    ObjectNode* parachute=nullptr;
    std::vector<std::pair<ObjectNode*,ObjectSoldierSkeleton150::BoneBinding>> boundParts;
    std::vector<ObjectNode*> inventory;
    std::vector<ObjectNode*> weapons; // BFSoldier +118 in pickup order, separate from indexed slots.
    struct WornPart {ObjectNode* object;int bone;std::optional<int> copyLinks;};
    std::vector<WornPart> wornParts;
    ObjectNode* equippedKit=nullptr; // The original +430 resolves this persistent kit by world object ID.
    std::function<void(int)> selectReplicatedItem;
    simd::float3 handPosition={0,0,0};float handFovModifier=1;
    std::shared_ptr<const ObjectTemplateDeclaration> explosivePack; // BFSoldierTemplate +2e4 after its manager lookup.
    std::shared_ptr<const ObjectTemplateDeclaration> medPack,repairPack;
    SoldierRecoveryState recovery;
    int inventoryType=-1;
    int kitId=-1; // BFSoldier+0x250, assigned by pickupKit's team template-name lookup.
    bool dead=false,firstPerson=false,hasPlayerInput=false;
    int occupantTeam=-1;
    float lodFraction=0,lodDistance=0; // Cached by updateVisibleSets/getLevelOfDetail (+248/+24c).
    float refillSoundElapsed=0;
    float collisionPoseTimer=0; // BFSoldier +0x5ac
    bool sampledFirstPerson=false;
    int weaponAnimationUpperState=-1;
    unsigned recoilState=0;
    std::optional<uint32_t> lastPredictedWeaponInput;
    std::weak_ptr<SoldierGeometry151> hitGeometry;
    AnimationRandom animationRandom;
    float verticalLook=0,horizontalLook=0;
    float movementTwist=0;
    uint16_t stateBits=0,motionBytes=0;
    SoldierStanceBlend stanceBlend{};
    SoldierSupport groundSupport;
    VehicleExitCollisionWindow exitCollisionWindow;
    uint32_t field3c8=UINT32_MAX;
    bool onMovingObject=false;
    void construct(ObjectNode&,const ObjectTemplateDeclaration&,ObjectPcoConstruction143&,
        const ObjectPcoServices143&,const std::function<StandardMeshInstance*(ObjectNode&)>&);
};
}
