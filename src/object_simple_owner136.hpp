// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "object_camera_owner.hpp"
#include "object_geometry_binding.hpp"
#include "object_precache136.hpp"
#include "object_response_dynamic140.hpp"
#include "object_physics_owner140.hpp"
#include "object_armor141.hpp"
#include "object_effect_owner141.hpp"
#include "object_response_point143.hpp"
#include "object_projectile_owner143.hpp"
#include "object_pco_owner143.hpp"
#include "object_distance_lod.hpp"
namespace bf {
struct ObjectSpring151;
struct ObjectiveManager161;
struct ObjectiveState161;
struct ClientSupplyDepot;
class RemoteSpawnPointManager;
struct ObjectSpawnPoint153;
struct VehicleSonarState;
struct ObjectSoldierLife151;
struct SoldierSoundProfile;
struct PassiveVehicleFloater;
struct PassiveVehicleWing;
struct ObjectRotationalConstruction149;
struct ObjectEngineState;
struct ObjectLandingGear153;
struct ObjectKitItem151;
struct ActiveKitState;
struct ObjectFirearmLife151;
struct BoneAnimation;
class AnimationInstance;
class ObjectSimpleOwner136;
struct RemoteFlagBaseState {
    bool flagAtBase=true;
    ObjectNode* flag=nullptr;
};
struct RemoteFlagState {
    float returnTime=-1;
    ObjectNode* base=nullptr; // Only the server links a newly created flag to its base.
};
struct RemoteControlPointState {
    int32_t team=-1;
    bool enabled=false;
    size_t index=0;
};
struct ObjectSimpleServices136 {
    ObjectIdentityRegistry* identities=nullptr;
    ObjectWorldRegistry* world=nullptr;
    ObjectResponseRegistry* responses=nullptr;
    ObjectGameContext* game=nullptr;
    CollisionTraversalContext* traversal=nullptr;
    ObjectDestroyQueue136* destruction=nullptr;
    ObjectPhysicsRegistry140* physics=nullptr;
    RemoteSpawnPointManager* spawnPoints=nullptr;
    std::function<uint8_t()> framesBeforeSleep;
    std::function<uint8_t()> pointFramesBeforeSleep;
    ObjectBundleInitializationServices bundleChildren;
    std::function<std::shared_ptr<const LodSelectorDeclaration>(const std::string&)> findLodSelector;
    std::function<std::function<float()>()> lodRenderView;

    std::function<void(ObjectNode&)> immediateDestroyChild;
    std::function<bool(int)> armorPlayerPresent;
    std::function<void(ObjectNode&,const ArmorState&)> clientArmorExplosion;
    std::function<void(ObjectNode&)> armorPartDetached;
    ArmorParticleOutput armorParticles;
    ParticleRandom* random=nullptr;
    ObjectEffectStartServices142 effects;
    ObjectProjectileConstructionServices143 projectile;
    ObjectPcoServices143 pco;
    std::function<void(ObjectNode&)> createNetworkable;
    std::function<void(ObjectNode&)> removeNetworkable;
    std::function<bool(ObjectNode&)> directNetworkablePresent;
    std::function<void(ObjectNode&)> unregisterKitWeapon;
    std::function<std::shared_ptr<const ObjectTemplateDeclaration>(ObjectNode&)> objectDefinition;
    std::function<StandardMeshInstance*(ObjectNode&)> geometryForObject;
    std::function<uint32_t()> soldierAnimationRandom;
    const SoldierSoundProfile* soldierSoundProfile=nullptr;
    std::function<std::shared_ptr<const AnimationStates>()> animationStates;
    std::function<const BoneAnimation&(const std::string&)> animationClip;
    std::function<ObjectSimpleOwner136*(ObjectNode&)> simpleOwner;
    std::function<double()> exactTime;
    std::function<void(std::shared_ptr<const ObjectTemplateDeclaration>)> precacheWeaponDependency;
    std::function<ObjectNode*(std::shared_ptr<const ObjectTemplateDeclaration>)> createWeaponChild;
    std::function<bool()> aiMainPresent;
    ObjectSoundInitializationServices sound;
    std::function<void(const std::string&)> configureSoldierSoundLanguage;
    // Actual geometry manager lookup/create. Null is its original missing
    // declaration/load result. Called only at the nonempty-geometry branch.
    std::function<std::shared_ptr<StandardMeshInstance>(const std::string&)> createGeometry;
    // A remote client's lookup (no IGameServer), supplied by its level manager.
    std::function<std::shared_ptr<const ObjectTemplateDeclaration>(const std::string&)> clientSpawnerTemplate;
    std::function<std::optional<int>(ObjectNode&)> itemIndex;
    std::function<void(const std::string&)> objectDiagnostic;
    ObjectNode** setupAreaObject=nullptr;
    ObjectiveManager161* objectiveManager=nullptr;
    std::function<int()> objectiveAttackerTicketsMod;
    std::function<void(const ObjectTemplateDeclaration&,simd::float3)> playSpawnerEffect;
    std::function<void(const ConquestControlPointDefinition&,size_t,int,int)> controlPointTeamSet;
    float simulationFps=30;
};
// Concrete SimpleObject/Bundle/EffectBundle/Emitter constructors with ordinary
// static/mobile/point components, Armor, geometry and child lifecycle. Decals,
// AI and started-emitter updates remain explicit boundaries. Actual network
// construction is supplied through the common initialization factory callback.
class ObjectSimpleOwner136 {
    struct Impl;std::unique_ptr<Impl> impl_;
public:
    ObjectSimpleOwner136(std::shared_ptr<const ObjectTemplateDeclaration>,ObjectSimpleServices136,bool derivedPcoBundle=false);
    ~ObjectSimpleOwner136();
    ObjectSimpleOwner136(const ObjectSimpleOwner136&)=delete;
    ObjectSimpleOwner136& operator=(const ObjectSimpleOwner136&)=delete;
    void construct(const std::function<void(ObjectNode&)>& onAllocated={});
    void initialize();
    void startEffect();
    void addPlayingEmitter();
    void removePlayingEmitter();
    void stopEffect();
    void destroy();
    void immediateDestroy();
    void resetPhysics(); // Actual component reset virtuals for this object only.
    ObjectNode* allocatedObject()const;
    RemoteControlPointState* controlPoint()const;
    ObjectiveState161* objective()const;
    float initialObjectiveCompletion()const;
    void setControlPointTeam(int32_t);
    ObjectNode& object()const;
    const std::string& name()const;
    void setName(const std::string&);
    void setSpawnerGroup(int32_t);
    void setSpawnerTeam(int32_t,std::optional<uint8_t> gameStatus);
    void playEffectOnObjectSpawner()const;
    int32_t spawnerTeam()const;
    std::optional<int32_t> spawnerStartingTeam()const;
    const ObjectIdentityEntry* identity()const;
    StaticObjectResponse* response()const;
    DynamicObjectResponse140* dynamicResponse()const;
    PointObjectResponse143* pointResponse()const;
    ObjectResponseRegistration* responseRegistration()const;
    DynamicPhysicsConstruction140* dynamicPhysics()const;
    PointPhysicsConstruction140* pointPhysics()const;
    ObjectRotationalConstruction149* rotational()const;
    bool destroyedByDamage()const;
    bool criticallyDamaged()const;
    void advanceClientRotation(simd::float3,float,std::optional<simd::float3> rootVelocity,bool recenter=false);
    ObjectSpring151* spring()const;
    const ClientSupplyDepot* supplyDepot()const;
    const ObjectSpawnPoint153* spawnPoint()const;
    const RemoteFlagBaseState* flagBase()const;
    const RemoteFlagState* flag()const;
    ObjectKitItem151* flagItem()const;
    VehicleSonarState* sonar()const;
    void playSonar(std::optional<float> modifier);
    PassiveVehicleFloater* floater()const;
    PassiveVehicleWing* wing()const;
    const simd::float4x4& wingRestPose()const;
    ObjectEngineState* engine()const;
    void sampleEngineSound(const EngineSoundInput&)const;
    ObjectLandingGear153* landingGear()const;
    const ObjectArmorConstruction141* armor()const;
    ArmorState* directArmorState();
    const ObjectEffectConstruction141* effect()const;
    const ObjectEmitterConstruction141* emitter()const;
    ObjectProjectileConstruction143* projectile()const;
    void playProjectileSound(bool start);
    const ObjectProjectileConstructionServices143& projectileServices()const;
    const SkeletalPose* skeleton()const;
    const AnimationInstance* animationInstance()const;
    void selectSoldierParachutePose(const char* suffix);
    void setSoldierWornPartActive(bool);
    void setSoldierParachuting(bool open);
    void selectAnimatedState(std::shared_ptr<const AnimationStates>,int);
    void animatedVisualUpdate(float);
    void bindSoldierBones(const SkeletalPose&,size_t first,unsigned count,float seconds);
    bool triggerSoldierRefillSound();
    void stageSoldierSoundContact(uint32_t material,float normalY);
    bool playSoldierVoice(unsigned patch);
    void bindHandheldToHand(const simd::float4x4&);
    const BoneAnimation& animationClip(const std::string&)const;
    const std::vector<std::pair<ObjectNode*,int>>& animationBindings()const;
    float sampleProjectileLifetime()const;
    StandardMeshInstance* geometryInstance()const;
    ObjectSoldierLife151* soldier()const;
    ObjectKitItem151* kitItem()const;
    ActiveKitState* activeWornPart()const;
    void setKitPartTeam(int team);
    ObjectFirearmLife151* firearm()const;
    ObjectStationCamera150* camera()const;
    const SkinnedMesh* skinnedMesh()const;
    ObjectPcoConstruction143* pco()const;
    ObjectProjectileConstruction143* projectileState();
    std::shared_ptr<const ObjectTemplateDeclaration> definition()const;
    void attachLodChild(ObjectSimpleOwner136&);
    ObjectNode* linkedEntryPco()const;
    void setChildId(int8_t);
    std::optional<int8_t> childId()const;
    void setNetworkByte(uint8_t);
    std::optional<uint8_t> networkByte()const;
    bool initialized()const;
    bool released()const;
    ObjectPrecacheInstance136 precacheInstance();
};
}
