// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "vehicle_model.hpp"
#include "particle_effects.hpp"
#include "positional_physics.hpp"
#include "vehicle_damage.hpp"
#include "object_selection.hpp"
#include "explosion.hpp"
#include <functional>
#include <deque>
namespace bf {
enum class EagleMountKind { CarGun, StationaryAA, ScoutGun, ScoutBomb, BomberGun, BomberBomb, RearGun, HeliRocket, FieldGun, TankGun, ShipGun, Flame, AirshipGun, AirshipBomb, BunkerGun };
struct EagleWeaponMount {
    EagleMountKind kind;
    float speed;
    int interval,damage;
    float muzzleOffset=0,barrelRecoil=0;
    bool bomb()const{return kind==EagleMountKind::ScoutBomb||kind==EagleMountKind::BomberBomb||kind==EagleMountKind::AirshipBomb;}
    bool explosive()const{return bomb()||kind==EagleMountKind::HeliRocket||kind==EagleMountKind::FieldGun||kind==EagleMountKind::TankGun||kind==EagleMountKind::ShipGun;}
};
struct VehicleProjectileDefinition {
    enum class EagleHandRound { Ordinary,Flame,Gas,Grenade,Charge };
    EagleHandRound eagleHand=EagleHandRound::Ordinary;
    int eagleBlastDamage=0;
    std::optional<int> eagleBulletDamage;
    std::string name,source,startEffect,endEffect,networkableInfo;
    VehicleModel model;
    // Direct root-attached visual children; their physics remains in model.
    std::vector<ParticleEffectPlacement> childEffects;
    // Subset whose attached EffectBundle::init dispatches message0. Attached
    // standalone emitters do not qualify, even with startAtCreation set.
    std::vector<ParticleEffectPlacement> creationEffects;
    // Initial contribution of direct, geometry-free EffectBundles with flat
    // leaf emitters. Absent if the graph or its lifecycle is unsupported.
    // The temporary AI object combines this with its physical hierarchy.
    std::optional<float> aiVisualChildRadius;
    ParticleDistribution lifetime{ParticleDistribution::Uniform,3,0,false};
    float gravityModifier=1,drag=0,mass=1,radius=10,force=150,yModifier=1;
    float minimumDamage=1,startLoseDamage=0,distanceToMinimumDamage=0,tracerScale=0;
    float explodeNearEnemyDistance=-1,proximityFusePrimer=-1,timeToRemoveTK=-1;
    int material=-1,secondaryMaterial=-1,damageType=2;
    // SimpleObjectTemplate starts at zero; ProjectileTemplate adds group8.
    // Response-component construction copies this to getCollisionGroups.
    uint32_t collisionGroups=8;
    bool pointPhysics=true,collisionEffect=false,onTimeEffect=false,dieAfterCollision=true;
    bool collisionPhysics=true; // ProjectileTemplate0x15cfb4 sets inherited +a8 bit1.
    bool dieAtObjectHit=false,stopAtEndEffect=false,invisible=false,invisibleAtEndEffect=false,detonateOnWater=true;
    bool sticky=false,damageOwner=false,useMMOnEndEffect=false;
    bool addToProjectileList=false;
    int projectileType=-1; // ProjectileTemplate constructor0x15cf68.
    // Bounded catalog projection of authored createNewInfo declarations.
    // This is local component/lifetime capability, not packet networking.
    bool networkableRegistered=false;
    bool poolSpriteChildren=false; // Flat, geometry-free effects with sprite emitters.
    std::optional<EagleWeaponMount> eagleWeapon;
};
// Local authoritative pool capability: full-body timed projectiles may carry
// flat, geometry-free FloatingBundle components. Packet replication and other
// pooled child lifecycles remain separate capabilities.
bool supportsLocalPooledProjectileBody(const VehicleProjectileDefinition&);
struct VehicleWeaponDefinition {
    std::string name,source,projectile,tracer,barrelEffect,input="c_pifire";
    // getName preserves spelling even though template lookup is case-insensitive.
    // initProjectilePool has exact, case-sensitive ExpPack/Landmine comparisons.
    std::string authoredName;
    std::string projectile2; // Template+0x24c, distinct from tracer+0x258.
    std::string visibleDummy; // FireArmsTemplate+0x264, independent of projectile.
    VehicleModel visibleDummyModel;
    // Preserve the authored ASM name; projected catalog IDs are not the
    // original AnimationStateMachine's indices.
    std::string fireCameraShakeState;
    std::vector<std::string> soundScripts;
    std::vector<ParticleEffectPlacement> childEffects;
    using SkeletonIKDeclaration=bf::SkeletonIKDeclaration;
    // Ordered construction declarations, not resolved skeleton bone IDs.
    // The original visual consumer needs the seated soldier's skeleton.
    std::vector<SkeletonIKDeclaration> skeletonIKDeclarations;
    struct IgnoredLegacyCommand {std::string command,value;int childIndex=-1;std::string source;size_t sourceLine=0;};
    // Exact stale authored commands rejected by this retail console. These
    // are retained for inspection, never treated as equivalent modern setters.
    std::vector<IgnoredLegacyCommand> ignoredLegacyCommands;
    struct Muzzle {V3 position={0,0,0},rotation={0,0,0};};
    std::vector<Muzzle> muzzles;
    V3 projectilePosition={0,0,0},rotationalSpeed={0,0,0};
    ParticleDistribution tracerInterval{ParticleDistribution::None,1,0,false};
    int magazineSize=30,magazines=3,ammoType=0,magazineType=0;
    int weaponLink=-1; // FireArmsTemplate +0x3e8, an item-container index.
    int guiIndex=0; // Original FireArmsTemplate+0x30c, retained GUI metadata.
    bool handheld=false;
    bool noFireCloseToVehicle=false;
    bool guidedControlTarget=false; // Resolved target is a PlayerControlObject.
    float velocity=200,roundsPerSecond=10,heatPerFire=0,coolingPerSecond=0,overheatDelay=0;
    float reloadTime=1,ejectClipTime=0,recoilSpeed=0,recoilSize=1,firingAcceleration=0;
    float singleBulletReloadTime=0;
    float fireDelay=0,hideDuringFireTime=0;
    float delayToUse=0; // Retail template field2bc; retained console/serialization metadata.
    bool destroyVehicleWhenNoAmmo=false;
    float minimumDeviation=0,maximumFireDeviation=0,fireDeviationIncrease=0,fireDeviationDecrease=0;
    bool addRootSpeed=true,asynchronous=false,blastAmmoCount=false;
    bool fireInCameraDof=false;
    bool fireOnce=false,altFireOnce=false; // FireArmsTemplate+0x2d8/+0x2d9.
    bool velocityDependentOnHeat=false;
    bool autoReload=false,startUnloaded=false,reloadOnlyWhenEmpty=false;
    bool discardPartialMagazine=true; // FireArmsTemplate constructor +0x3da.
    bool topUpPartialMagazine=false; // BFV dropClipOnReload=0 refills the leading magazine.
    bool disableWhenFired=false; // Template+0x3f2 disables dummy children at fire completion.
    bool hasMag=true; // Template+0x34c, ammunition HUD metadata, not magazine allocation.
    // Restricted to the recovered ordinary mounted human-input branch.
    // Unrecovered controls/presentation are rejected by catalog loading.
    std::optional<EagleWeaponMount> eagleMount;
};
struct VehicleWeaponCatalog {
    bool eagleBlastPresentation=false,eagleRocketSmoke=false;
    std::map<std::string,VehicleWeaponDefinition> weapons;
    std::map<std::string,VehicleProjectileDefinition> projectiles;
    std::map<std::string,VehicleModel> guidedTargets;
    std::map<std::string,Mesh> meshes;
    std::vector<std::string> issues;
    // Original nonfatal declaration rejections, separate from missing features.
    std::vector<std::string> consoleWarnings;
    static VehicleWeaponCatalog load(Vfs&,const VehicleModels&,
        const std::function<bool(const std::string&)>& cameraShakeSupported={},
        SceneAiHierarchies* missingHierarchy=nullptr,bool remoteStations=false);
};
struct VehicleWeaponShot {
    std::string weapon,projectile,barrelEffect;
    int barrel=-1;
    M4 world=matrix_identity_float4x4,barrelWorld=matrix_identity_float4x4;
    V3 velocity={0,0,0},angularVelocity={0,0,0};
    bool tracer=false;
    bool guidedControl=false;
    // Native ownership marker: the synchronous firing context has already
    // created this object. A caller must not realize the returned shot twice.
    bool realized=false;
    // Projectile+148 retains the source template chosen at fireBarrel time.
    std::string damageTemplate;
};
struct VehicleWeaponFireContext {
    // Game::getCurrentInputIndex(), not render-frame or projectile counters.
    uint32_t inputIndex=0;
    // BFPlayer::getCamera()->IObject absolute transform. The render camera's
    // getTransformation output (external view, smoothing, shake) is different.
    std::optional<M4> cameraObjectWorld;
    // Once per accepted firing cycle, before launch/spread/projectile creation.
    // Caller applies the original local-human, camera, and resolved state>0
    // gates and triggers the soldier-owned shake state. It consumes no RNG.
    std::function<void(const std::string&)> beforeProjectiles;
    // Original IPlayer exists and is neither remote nor AI (vtable+54/+5c).
    bool localHumanPlayer=false;
    // Original Reload ends zoom after starting the reload/sound state.
    std::function<void()> reloadStarted;
    // Magazine type 2 takes Fire's IPlayer, including a bot on the host.
    // A delayed shot retains that player and samples the current weapon pose.
    std::optional<int> scoutPlayer;
    std::function<void(int)> placeScoutCamera;
    // Fire0xe8a10..e8b6c routes reload message9 through a soldier owner.
    // Callback performs the message before any reload timer/animation starts.
    std::function<void()> forwardReloadMessage;
    // The AI IWeapon callback occurs after real projectile construction and
    // muzzle children, before heat/deviation. State-only callers may realize
    // returned shots later; live contexts do so here, before the firing timer.
    // With AI listeners synchronous realization is required. Returned shots
    // are marked realized and must not spawn again.
    std::function<void(const std::vector<VehicleWeaponShot>&)> realizeProjectiles;
    // fireBarrel sends message 0 to the generated visible barrel at this index
    // before hiding its dummy or selecting/creating the projectile.
    std::function<void(const VehicleWeaponShot&)> startBarrelEffect;
    // Accepted Fire phases also run when fakeFire suppresses fireBarrel.
    // Non-asynchronous child messages follow the timer, before IWeapon listeners;
    // acceleration follows listeners, and local soldier recoil follows heat.
    // Keep these distinct from projectile realization and its empty batches.
    std::function<void()> fireChildren,applyFiringAcceleration,calculateSoldierRecoil;
    // fireBarrel0xe9d3c: controlled BFSoldier uses the FireArms template;
    // otherwise the controlled object's hierarchy-root template is selected.
    std::optional<std::string> projectileSourceTemplate;
};
struct VehicleWeaponUpdateCallbacks {
    // Normal update releases a primary once-latch before ordinary timers.
    std::function<void()> primaryReleased;
    // Called at the original ordinary-update Fire call. Supply current launch
    // inputs to fireFromUpdate; do not reuse the triggering input's transform.
    // released is true only for alternate-fire strength release, whose caller
    // must trigger the original soldier fire animation AFTER this Fire call.
    std::function<void(bool released)> fire;
    // Present only for an actual immediate BFSoldier parent. The callback
    // publishes finished ammo before applying that soldier's selection gates.
    std::function<void()> selectBestLoadedWeapon;
    std::function<void()> destroyVehicleWhenNoAmmo;
    std::function<void()> reloadStarted;
    // handleUpdate0xe6b14..e6bbc: BFSoldier parent receives message9;
    // ordinary mounted/non-soldier owners dispatch to this FireArms instead.
    std::function<void()> forwardReloadMessage;
};
// FireArms ordinary mounted branch. Keep one instance per live FireArms node.
// update runs in the object's fixed update phase. trigger handles the original
// held fire message at its caller's input phase; it does not advance time.
std::deque<int> originalFirearmMagazines(const VehicleWeaponDefinition&,int weaponLink);
uint32_t originalFirearmTracerInterval(const VehicleWeaponDefinition&,ParticleRandom&);
class VehicleWeaponState {
    friend class HandWeaponState;
    friend struct ObjectFirearmLife151;
    VehicleWeaponDefinition definition_;
    ParticleRandom random_;
    ParticleRandom* sharedRandom_;
    uint32_t tracerCountdown_=0;
    unsigned activeBarrel_=0;
    std::deque<int> magazines_;
    unsigned sharedShotCost_=1;
    int* sharedLooseAmmo_=nullptr; // Owned by the local soldier inventory.
    int& currentRounds(){return sharedLooseAmmo_?*sharedLooseAmmo_:magazines_.front();}
    std::vector<bool> dummyVisible_;
    std::vector<bool> dummyDisabled_; // Object flag1, independent of render flag2.
    int32_t reserveReloadRounds_=0; // FireArms+0x298, constructor0xe4cb0.
    int32_t refillSoundAmmo_=0; // FireArms+0x2a0; constructor/finishFire/refill check.
    float fireRemaining_=0,overheatRemaining_=0,reloadRemaining_=0,ejectRemaining_=0,heat_=0;
    float fireDelayRemaining_=0,hideRemaining_=0;
    float recoilRemaining_=0,recoilSine_=0;
    float fireDeviation_=0,deviation_=0,aiDeviation_=0;
    uint32_t reloadSerial_=0,fireSerial_=0;
    bool firedPending_=false,localHumanMessage_=false,clipCanEject_=true;
    bool delayedFire_=false,receivedFire_=false,deferredLocalHuman_=false;
    std::optional<int> deferredScoutPlayer_;
    bool fakeFire_=false; // FireArms+0x29d; constructor0xe4cb8.
    // FireArms ctor0xe4c58 initializes all three clocks to zero, latches false.
    float inputTime_=0,lastFireTime_=0,lastAltTime_=0;
    bool fireLatch_=false,altLatch_=false;
    bool recordFireMessage(bool alternate);
    void enableMessageLatches();
    bool updateMessageLatches();
    std::vector<std::weak_ptr<std::function<void()>>> fireCallbacks_;
    uint32_t nextTracerInterval();
    void finishFiring(const std::function<void()>& destroyVehicle={});
    std::vector<VehicleWeaponShot> fire(const M4&,V3,float,float,const VehicleWeaponFireContext*);
public:
    explicit VehicleWeaponState(VehicleWeaponDefinition,uint32_t randomSeed=ParticleRandom::initialSeed,ParticleRandom* sharedRandom=nullptr,
        std::optional<uint32_t> constructedTracerCountdown={});
    void update(float dt,float simulationFps,const std::function<void()>& forwardEjectMessage={},
        const VehicleWeaponUpdateCallbacks* callbacks=nullptr);
    // PCO::handlePlayerInput calls this before child input, once per input
    // sample. It is independent of the ordinary update timer and delta time.
    void updateInputDeviation();
    // Original reload message gates. Empty magazines are removed; the original
    // discard flag controls partial clips. -1 count supplies unlimited refills.
    bool reload(bool localHumanPlayer=false,const std::function<void()>& reloadStarted={});
    // Message8 uses a null player when requested by normal update. The caller
    // must preserve the original parent's message/stance gate before dispatch.
    bool ejectClip();
    std::vector<VehicleWeaponShot> trigger(bool held,const M4& weaponWorld,V3 rootLinearVelocity,
        float worldGravity,float simulationFps,const VehicleWeaponFireContext* context=nullptr);
    // Actual forwarded message6/7. Both clocks are recorded even when this
    // firearm binds the other input; only its selected channel starts Fire.
    std::vector<VehicleWeaponShot> triggerMessage(bool alternate,const M4&,V3,float,float,const VehicleWeaponFireContext*);
    // Called only from update's callback, bypassing input-message gates as the
    // original direct Fire call does. Retains the originating player identity.
    std::vector<VehicleWeaponShot> fireFromUpdate(const M4&,V3,float,float,const VehicleWeaponFireContext*);
    const VehicleWeaponDefinition& definition() const{return definition_;}
    const std::vector<bool>& dummyVisibility() const{return dummyVisible_;}
    const std::vector<bool>& dummyDisabled() const{return dummyDisabled_;}
    int ammo() const{return sharedLooseAmmo_?*sharedLooseAmmo_:magazines_.front();}
    void bindLooseAmmo(int& amount,unsigned cost=1);
    int totalAmmo() const;
    // Loose-ammunition pickups top up the live pool without inserting a magazine.
    bool spendLooseRound();
    bool giveLooseRounds(unsigned amount,unsigned maximum);
    // Supply rounds, returning unused rounds. Distinct from changing clips.
    // A handheld caller must forward requested message9 through its soldier;
    // a standalone mounted weapon sends that message to itself.
    unsigned reloadAmmo(unsigned,const std::function<void()>& forwardReloadMessage={},const std::function<void()>& refillSound={});
    size_t magazineCount() const{return magazines_.size();}
    // Battle Royale: rounds are carried loose, for every gun that takes them. The magazines behind the one in the gun
    // only show how many there are, and reloading tops up the one in the gun.
    void carryRounds(int inGun,int inPocket);
    int roundsBehind() const{int n=0;for(size_t i=1;i<magazines_.size();++i)n+=magazines_[i];return n;}
    const std::deque<int>& magazineAmmo() const{return magazines_;}
    float heat() const{return heat_;}
    float fireRemaining() const{return fireRemaining_;}
    float modelRecoilRemaining() const{return recoilRemaining_;}
    float overheatRemaining() const{return overheatRemaining_;}
    float reloadRemaining() const{return reloadRemaining_;}
    float ejectRemaining() const{return ejectRemaining_;}
    float fireDelayRemaining() const{return fireDelayRemaining_;}
    float hideRemaining() const{return hideRemaining_;}
    bool delayedFirePending() const{return delayedFire_;}
    // WeaponFireArm::getProjectileOrigin and hasAsynchronousFire followed by
    // BAPAAimAtObject/Point's component-wise multiply for the active barrel.
    V3 aiProjectileOrigin() const;
    float deviation() const{return deviation_;}
    float aiDeviation() const{return aiDeviation_;}
    // Original set/getFakeFire0xec3b4/0xec3c0. Fake fire suppresses only
    // fireBarrel/projectile creation; the ordinary firing state still advances.
    bool setFakeFire(bool value){fakeFire_=value;return value;}
    bool fakeFire()const{return fakeFire_;}
    // setAIDeviation0xec3c8 writes, invokes virtual updateDeviation(false),
    // then restores the AI term consumed by that update. HandFireArms supplies
    // its actual owner-input override; absence selects base FireArms.
    void setAiDeviation(float,const std::function<void()>& updateDeviation={});
    float accumulatedFireDeviation() const{return fireDeviation_;}
    uint32_t reloadSerial() const{return reloadSerial_;}
    // Accepted Fire dispatch, including original sound-only items with no
    // projectile. Projectile count cannot represent the detonator's sound.
    uint32_t fireSerial() const{return fireSerial_;}
    // FireArms addFireCallback appends in registration order. The token owns
    // the native callback lifetime; releasing it safely unregisters it without
    // borrowing a destroyed/dropped HandWeapon's address.
    using FireCallback=std::shared_ptr<std::function<void()>>;
    FireCallback addFireCallback(std::function<void()>);
    bool coolingDown() const{return fireRemaining_>0||overheatRemaining_>0||reloadRemaining_>0;}
    // Call after ordinary update, retaining the first local translation.
    // Rotation comes from currentLocal, so an aimed barrel keeps its orientation.
    M4 recoilTransform(M4 currentLocal,V3 originalLocalTranslation) const;
};
// Fire wakes the root and adds this acceleration at the weapon object's world
// position once per successful firing cycle, not once per projectile/barrel.
V3 originalWeaponFiringAcceleration(const VehicleWeaponDefinition&,const M4& weaponWorld);
// fireBarrel's deterministic input-index/barrel spread. The original's strict
// table-index wrap (including index1024) and separate velocity additions matter.
V3 originalWeaponLaunchVelocity(const M4& basis,float speed,float deviation,
    uint32_t inputIndex,int barrel,float forwardStrength=1);
// Original getDamage's distance falloff, before server impact-angle/material
// and damage-policy scaling. The cached template material takes precedence;
// the collision material is used only when that material lookup was absent.
float originalProjectileDamage(const VehicleProjectileDefinition&,const DamageMaterials&,V3 start,V3 impact,
    std::optional<uint32_t> fallbackCollisionMaterial={});
struct VehicleProjectileCollisionAction {
    bool notify=false,reset=false,continueResponse=false;
};
// Projectile::handleCollision ordinary non-sticky branch. The caller delivers
// notify before reset, and owns server direct/radial damage and material FX.
VehicleProjectileCollisionAction originalProjectileCollision(const VehicleProjectileDefinition&,
    bool active,bool objectHit,bool soldierHit,bool soldierImmune,int targetMaterial);
// handleUpdate's ordinary phase, before message dispatch and physics. The
// activation world-time snapshot is float; WorldPref::mWorldTime is double.
// Preserve root sphere culler order (Bin, then Quad); do not sort or add team,
// active, owner, or collision-flag filters. Stop at the first accepted target.
std::optional<CollisionCandidateRequest> originalProjectileProximityRequest(
    const VehicleProjectileDefinition&,V3 position,double worldTime,float activationWorldTime,
    uint32_t updateMask,bool ended);
struct VehicleProjectileProximityTarget {
    uint32_t flags=0;
    bool hasArmor=false,soldier=false,hasPhysics=false;
    float mass=0;
    V3 position={0,0,0},velocity={0,0,0};
};
// Inputs come from the candidate's own physics component: mass and linear
// speed. Projectile immersion is the retained getUnderWater value, not a new
// geometric water test. This is a post-grid check; no line-of-sight is queried.
bool originalProjectileProximityTarget(const VehicleProjectileDefinition&,V3 projectilePosition,
    float projectileMass,float projectileImmersion,const VehicleProjectileProximityTarget&);
enum class VehicleProjectileMessageAction {None,Reset,Detonate};
VehicleProjectileMessageAction originalProjectileMessage(const VehicleProjectileDefinition&,
    uint32_t message,bool ended);
struct VehicleProjectileEndEffectPlan {
    std::string effect;
    V3 position={0,0,0},up={0,1,0};
    std::optional<ExplosionParameters> blast;
    uint32_t blastMaterial=UINT32_MAX;
};
// Projectile::startEndEffect's no-ancestor-Armor branch (ordinary unattached
// shells). Dispatch authored effect first, then blast, with no excluded Armor;
// this is separate from collision notification/direct hit damage. The caller
// marks ended/detonated before dispatch and resets afterward (or posts message
// 0x18 after .2f for a networkable projectile). No network lifecycle is implied.
VehicleProjectileEndEffectPlan originalUnattachedProjectileEndEffect(
    const VehicleProjectileDefinition&,const DamageMaterials&,V3 position);
// PointPhysicsNode's four quarter-step integrations, followed by next-frame
// gravity. Geometry projectiles must use their full
// retained physics graph (the FighterBomb has two authored wing children).
void originalPointProjectileStep(PositionalPhysics&,const VehicleProjectileDefinition&,
    float seconds,float worldGravity);
struct VehicleTracerScale {V3 scale={1,1,1};bool finished=false;};
// Projectile activation starts scale at identity. handleUpdate grows a tracer
// using the original double timer and its float activation-time snapshot.
VehicleTracerScale originalProjectileTracerScale(const VehicleProjectileDefinition&,
    V3 velocity,double currentTime,float activationTime);
}
