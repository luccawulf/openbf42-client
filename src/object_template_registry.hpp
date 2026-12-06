// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ai_startup.hpp"
#include "console_arguments.hpp"
#include "object_graph.hpp"
#include "object_physics_owner140.hpp"
#include "object_armor_template141.hpp"
#include "object_effect_template141.hpp"
#include "portal_manager.hpp"
#include "object_construction_tail.hpp"
#include <memory>
namespace bf {
class ObjectConstructionSoundTemplate;
struct ObjectiveTemplate161;
struct ObjectParticleTemplate140;
struct ObjectParticleParameters;
struct LensFlareDefinition;
struct ObjectProjectileTemplate143;
struct ObjectPcoTemplate143;
struct ObjectSpringTemplate151;
struct ObjectKitTemplate151;
struct ObjectFireArmsTemplate151;
struct ObjectKitPartTemplate151;
struct ObjectFloaterTemplate149;
struct ObjectEngineTemplate149;
struct ObjectSeatTemplate150;
struct ObjectSpawnerDefinition;
struct SkeletalPose;
struct AnimationStates;
struct ObjectAnimatedTemplate150;
struct ObjectSoldierSkeleton150;
struct ObjectStationCameraTemplate150;
struct SupplyDepotDefinition;
struct ConquestControlPointDefinition;
struct ObjectSpawnPointTemplate153;
struct VehicleSonar;
struct ObjectRotationalTemplate149;
struct LandingGearThresholds153;
struct AreaSoundDefinition;
struct PassiveVehicleWing;
struct FlagBaseTemplate {
    simd::float3 flagPosition{},flagRotation{};
    std::optional<int> team; // FlagBaseTemplate does not initialize +0x190 or +0x194.
    std::optional<float> radius;
    std::string flagTemplate;
};
// A plain Item or a CTF Flag (classes 0x9492/0x949a): the settings
// Objects/Items/Flag/Objects.con gives every flag (0.20.0).
struct ItemFlagTemplate {
    std::optional<int> team;
    std::optional<float> radius,timeToRespawn;
};
struct ObjectTemplateChild {
    std::string name;
    AiStartupSource source;
    std::map<std::string,AiStartupSource> propertySources;
    simd::float4x4 relative=matrix_identity_float4x4;
    int variantCount=-1; // TemplateInfo +0x10, construction selection is separate.
    uint32_t startOnEffects=0;
};
struct ObjectTemplateDeclaration {
    ObjectTemplateDeclaration();
    std::string name,type,geometryName,aiTemplateName,lodSelectorName,networkableInfo;
    std::shared_ptr<LensFlareDefinition> lensFlare;
    std::shared_ptr<ObjectSoldierSkeleton150> soldierSkeleton;
    std::shared_ptr<ObjectKitTemplate151> kit;
    std::shared_ptr<ObjectFireArmsTemplate151> firearms;
    std::shared_ptr<ObjectKitPartTemplate151> kitPart;
    std::string radioLanguage; // BFSoldierTemplate +0x390.
    // Original effect-template resource state. SpriteParticle is the console
    // name registered for SpriteParticleNewTemplate (CID 0x94a0).
    std::string emittedTemplateName,spriteTextureName;
    std::shared_ptr<ObjectParticleTemplate140> particle;
    std::shared_ptr<ObjectParticleParameters> spriteParameters;
    std::shared_ptr<ObjectProjectileTemplate143> projectile;
    std::shared_ptr<ObjectSpawnerDefinition> spawner;
    std::shared_ptr<ObjectiveTemplate161> objective;
    std::shared_ptr<ObjectStationCameraTemplate150> stationCamera;
    std::shared_ptr<SupplyDepotDefinition> supplyDepot;
    std::shared_ptr<FlagBaseTemplate> flagBase;
    std::shared_ptr<ItemFlagTemplate> itemFlag;
    std::shared_ptr<ObjectSpawnPointTemplate153> spawnPoint;
    std::shared_ptr<VehicleSonar> sonar;
    std::shared_ptr<ObjectAnimatedTemplate150> animated;
    std::shared_ptr<ObjectRotationalTemplate149> rotational;
    std::shared_ptr<LandingGearThresholds153> landingGear;
    std::shared_ptr<PassiveVehicleWing> wing;
    float cullRadiusScale=1; // ObjectTemplate +0x34.
    simd::float3 firearmProjectilePosition{}; // FireArmsTemplate +0x27c.
    int firearmAmmoType=0; // FireArmsTemplate +0x2b0; also inherited by HandFireArms.
    std::shared_ptr<ObjectPcoTemplate143> pco;
    std::shared_ptr<ObjectSeatTemplate150> seat;
    std::optional<float> entryRadius; // EntryPointTemplate +0x178.
    std::shared_ptr<ObjectSpringTemplate151> spring;
    std::shared_ptr<ObjectFloaterTemplate149> floater;
    std::shared_ptr<ObjectEngineTemplate149> engine;
    std::shared_ptr<ObjectEffectTemplate141> effect;
    std::shared_ptr<ObjectEmitterTemplate141> emitter;
    bool spriteUseMipMaps=true;
    mutable bool spriteGeometryBuilt=false,spriteTextureLoaded=false;
    bool spriteProjectedLightmap=false; // ParticleSystemTemplate ctor +0x5f4.
    AiStartupSource source;
    std::map<std::string,AiStartupSource> propertySources;
    // Native admission provenance. An unimplemented/rejected command must not
    // become an invented constructor default when this declaration is built.
    std::vector<AiStartupCommand> unappliedCommands;
    std::vector<ObjectTemplateChild> children;
    uint32_t templateClass=0;
    std::optional<uint32_t> assignedId; // ObjectTemplate+20, set by its manager.
    uint32_t id()const;
    // Original ObjectTemplate +0x24 is shared mutable template state. It is
    // independent of SimpleObjectTemplate +0xa8 component/physics flags.
    mutable uint32_t baseFlags=0;
    SimplePhysicsProperties140 simplePhysics;
    uint32_t simplePhysicsFlags=0;
    uint32_t simplePhysicsKnownMask=0x7f; // Original ctor preserves undefined bit7.
    // SimpleObjectTemplate constructor +0xa9/+0xb0. StaticResponse ignores
    // permanent grip, but construction still reads the authored template value.
    uint8_t permanentGrip=1;
    uint32_t collisionGroups=0;
    bool hasArmor=false;
    bool noCollisionAsDestroyed=false,explodePartAtDestroy=false;
    uint32_t material=UINT32_MAX; // SimpleObjectTemplate+c0; lookup does not create a record.
    ObjectArmorTemplate141 armor;
    uint8_t destroyed=0;
    PortalPassingDefinition portalPassing;
    std::shared_ptr<ObjectConstructionSoundTemplate> sound;
    // Diagnostic provenance for ordered load commands, including disabled
    // calls. These are commands, not a parallel performance/filename list.
    std::vector<AiStartupSource> soundScriptCommands;
    std::shared_ptr<AreaSoundDefinition> area;
    std::optional<float> obstacleDamage;
    std::shared_ptr<ConquestControlPointDefinition> controlPoint;
};
struct LodSelectorDeclaration {
    std::string name,type;
    AiStartupSource source;
    std::vector<float> distances;
    std::vector<AiStartupSource> distanceSources;
    std::vector<float> comparisons;
    float comparisonDistance=0;
    std::string path;
    bool hasDestroyedLod=false;
    std::vector<AiStartupCommand> unappliedCommands;
};
ObjectTemplateFlags originalObjectTemplateFlagBinding(std::shared_ptr<const ObjectTemplateDeclaration>);
// Bounded ordered declaration consumer. Unknown classes/commands are reported;
// no generic object factory, asset-name substitutions or whole-mod admission.
class ObjectTemplateRegistry {
    std::map<std::string,std::shared_ptr<ObjectTemplateDeclaration>> objects_;
    std::map<uint32_t,std::shared_ptr<ObjectTemplateDeclaration>> ids_;
    uint32_t nextId_=0; // ObjectTemplateManager+20, distinct from object IDs.
    std::vector<std::shared_ptr<ObjectTemplateDeclaration>> ordered_;
    std::shared_ptr<ObjectTemplateDeclaration> active_;
    std::map<std::string,std::shared_ptr<LodSelectorDeclaration>> selectors_;
    std::shared_ptr<LodSelectorDeclaration> activeSelector_;
    OriginalConsoleBoolArgument destroyedLodArgument_;
    std::map<std::string,std::string> stringArguments_;
    int vehicleCameraShakeArgument_=0; // Static extraction slot of the registered console property.
    float collisionBoneThreshold_=0,collisionBoneShift_=0;
    int32_t collisionBoneMaterial_=0;
    std::map<std::string,OriginalConsoleBoolArgument> cameraBoolArguments_,firearmBoolArguments_,emitterBoolArguments_,templateBoolArguments_;
    std::map<std::string,OriginalConsoleBoolArgument> supplyBoolArguments_,sonarBoolArguments_,spawnBoolArguments_;
    int activeMember_=0; // Shared original BundleTemplate static, not per object.
    bool unadmittedSelection_=false,unadmittedSelector_=false;
    AiStartupCommandResult dispatchImpl(const AiStartupCommand&);
public:
    // Reached loadSoundScript calls need the real shared console directory,
    // sound settings and parser. Empty services never imply a silent loader.
    ObjectSoundScriptServices soundScripts;
    // ObjectTemplate.texture is an immediate resource operation, not merely
    // a saved filename. A real texture-manager owner must supply this setter.
    std::function<void(ObjectTemplateDeclaration&,const std::string&)> spriteTexture;
    std::function<std::string(const std::string&)> loadFlareTexture;
    // ProjectileTemplate::setGeometry performs a template lookup immediately
    // (including lazy declaration/selection), without creating mesh resources.
    std::function<void(const std::string&)> projectileGeometryLookup;
    std::function<std::shared_ptr<const SkeletalPose>(const std::string&)> loadSkeleton;
    std::function<std::shared_ptr<const AnimationStates>()> soldierAnimations;
    // Shared manager creation path for console commands and engine-created
    // templates. Success selects the new template; duplicates clear selection.
    // Only full recovered class names are admitted, as in dispatch below.
    std::shared_ptr<const ObjectTemplateDeclaration> createTemplate(
        const std::string& type,const std::string& name,AiStartupSource);
    AiStartupCommandResult dispatch(const AiStartupCommand&);
    void acknowledgeExternalCommand(const AiStartupCommand&);
    std::shared_ptr<const ObjectTemplateDeclaration> find(const std::string&)const;
    std::shared_ptr<const ObjectTemplateDeclaration> find(uint32_t)const;
    uint32_t nextId()const{return nextId_;}
    std::shared_ptr<const ObjectTemplateDeclaration> active()const;
    // Native manager activation of an existing owned declaration.
    void select(std::shared_ptr<const ObjectTemplateDeclaration>);
    std::shared_ptr<const LodSelectorDeclaration> findLodSelector(const std::string&)const;
    std::shared_ptr<const LodSelectorDeclaration> activeLodSelector()const;
    std::vector<std::shared_ptr<const ObjectTemplateDeclaration>> declarations()const;
    std::shared_ptr<const ObjectTemplateDeclaration> declarationAt(size_t index)const{return ordered_.at(index);}
    size_t size()const{return objects_.size();}
};
}
