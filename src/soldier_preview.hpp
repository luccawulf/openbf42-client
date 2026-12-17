// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "soldier_frame.hpp"
#include "soldier_motion.hpp"
#include "scene.hpp"
#include "terrain.hpp"
#include "materials.hpp"
#include "animation_state.hpp"
#include "soldier_stance.hpp"
#include "soldier_look.hpp"
#include "soldier_health.hpp"
#include "gameplay_audio.hpp"
#include "camera_shake.hpp"
#include "soldier_recovery.hpp"
#include <memory>
namespace bf {
namespace net {class SoldierMotionReceiver150;}
struct SoldierLadderGeometry;
class SoldierVehicleContacts;
class SoldierCollisionPoints;
struct CollisionObjectState;
struct ObjectContact;
class ArmorState;
class SoldierSkeletonCollision;
struct SoldierVisualDefinition;
struct SkeletalPose;
struct SoldierPreviewSettings {
    float mass,drag;
    // Literal projection of CommonSoldierData.inc, NOT ObjectTemplate creation.
    static SoldierPreviewSettings load(const std::string&);
};
struct SoldierPreviewInput {
    float forward=0,strafe=0,mouseX=0,mouseY=0;
    bool walk=false,jump=false,crouch=false,prone=false,parachute=false;
    bool fire=false,alternateFire=false;
    float recoilX=0,recoilY=0;
    uint64_t equipmentActions=0;
    V3 equipmentAcceleration{};
    bool overrideAirMovement=false;
};
// Cocoa integration adapter. Edges and relative deltas remain pending until a
// physics/input tick samples them; catch-up ticks do not replay them. Original
// Carbon event timing and OS acceleration are not reproduced by this adapter.
struct SoldierPreviewControls {
    float mouseX=0,mouseY=0;
    bool jump=false,prone=false,parachute=false;
    SoldierPreviewInput sample(SoldierPreviewInput held,float sensitivity,bool invert=false);
};
// Restricted unarmed integration, using the viewer's flattened scene and
// private animation seed. This is NOT complete original object construction.
// Optional heading alone preserves the earlier fixed-heading regression trial;
// adding look limits enables recovered input turning and full camera transforms.
// Swimming opt-in adds original swim state changes, water callbacks and the
// geometry drag branch with resolved neutral BodyCollision bounds. The default
// retains the earlier simple-drag land fixture for reproducible regression.
// Terrain, scene meshes and material definitions must outlive this preview.
class SoldierPreview {
    friend class SoldierVehicleContacts;
    struct Impl;
    std::shared_ptr<Impl> impl;
public:
    SoldierPreview(const Terrain&,const Scene&,const ContactMaterials&,float mass,float drag,V3 spawn,
        const AnimationStates* animations=nullptr,const SoldierPoseCameras* cameras=nullptr,
        std::optional<float> initialHeading={},const SoldierLookLimits* lookLimits=nullptr,bool swimming=false);
    ~SoldierPreview();
    // Keep this exact soldier generation alive across replacement of the local player facade.
    std::unique_ptr<SoldierPreview> pinLife() const;
    SoldierPreview(const SoldierPreview&)=delete;
    void update(double seconds,float forward,float strafe,bool walk,float yaw,bool jump=false,bool crouch=false);
    // Physics/input tick ONLY. Prone is an already-sampled original input, not
    // a held keyboard button. It requires the explicit fixed-heading trial.
    void step(float forward,float strafe,bool walk,float yaw,bool jump=false,bool crouch=false,bool prone=false);
    void stepInput(const SoldierPreviewInput&);
    void stepInput(const SoldierPreviewInput&,const std::function<void()>& worldStep,
        const std::function<void(float)>& vehicleContacts={});
    // Independent root-player phases. Call begin for ALL players, integrate
    // for ALL admitted players, then the shared world once, then finish for
    // each admitted player. Inputs are already decoded original actions;
    // no queue, bot decision, global clock or weapon seed is manufactured.
    // The existing local stepInput wrapper keeps its keyboard-only contract.
    // Requires the swimming-enabled root path; the older development-only
    // water rollback and mounted controlled-object subtree are not included.
    bool beginPlayerSimulation(const SoldierPreviewInput&);
    void integratePlayerSimulation();
    // Opt-in shared pre-response grid drain. IDs are actual manager IDs (or
    // explicitly labelled fixture inputs), never player/Information IDs or
    // this preview's private scene-count registry key. Set once per actor life.
    void setWorldGridObjectId(uint32_t);
    std::optional<uint32_t> worldGridObjectId()const;
    // ObjectManager mobile collision registry for this BFSoldier's own object.
    bool registeredCollisionMover()const;
    void bindAIGridUpdate(uintptr_t identity,std::function<void(uintptr_t)>);
    void unbindAIGridUpdate(uintptr_t expectedIdentity);
    static void validateGridCohort(const std::vector<SoldierPreview*>&);
    // Manager calls prepare after ALL integration, then updates its other
    // actual world cullers, then finish before ANY response gathering.
    // The returned order is retained for finish, never independently resorted.
    static std::vector<SoldierPreview*> prepareGridCohort(std::vector<SoldierPreview*>);
    static void finishGridCohort(const std::vector<SoldierPreview*>&);
    void finishPlayerSimulation(uint32_t worldCollisionStamp,
        const std::function<void(float)>& vehicleContacts={});
    bool playerSimulationPending()const;
    bool canBeginPlayerSimulation()const;
    // The player lost this controlled object during its normal/world phase.
    // Commit only the native normal clock; ordinary object managers own the
    // dead body's remaining physics. Never runs another input or world tick.
    void releasePlayerSimulation();
    // Narrow local seat ownership: root movement is suspended while attached.
    void attachVehicleSeat(ObjectNode&,bool seatless=false);
    void refreshVehicleSeat();
    void detachVehicleSeat(M4 world,V3 inheritedVelocity);
    void leaveVehicleSeat(M4 world,V3 inheritedVelocity);
    void resetServerVehicleExitPhysics();
    void inheritVehicleExitVelocity(V3);
    void rememberVehicleExit(ObjectNode&);
    void rememberVehicleExit(ObjectNode&,float lastCollisionHeight);
    void advanceVehicleMessages(float seconds);
    // PCO::handlePlayerInput forwards the same packet to the retained soldier
    // BEFORE its child cameras. This advances look/ASM input only; normal,
    // skeletal animation and vehicle physics retain their existing clocks.
    void updateMountedLook(const SoldierPreviewInput&,const SoldierSeatLook& seat={});
    void updateMountedNormal(float seconds);
    // Independent dead objects: ordinary normal phase, newest-first mobile
    // integration, all response gathers, then all response solves. Never call
    // these on the local player too, or recursively advance the global world.
    void updateRetainedNormal(float seconds);
    void integrateRetained();
    void gatherRetainedContacts(const std::function<void(float)>& vehicleContacts={});
    void solveRetainedContacts();
    bool seated() const;
    void updateInput(double seconds,const std::function<SoldierPreviewInput()>& sample);
    simd::float4x4 cameraWorld() const;
    // cameraWorld() in the soldier's own frame (look and shake, without his place on the map), so
    // drawing can hang the hands off the camera exactly however far out the map he is.
    simd::float4x4 cameraInSoldier() const;
    // The same camera as the next simulation step would turn it with this much
    // mouse movement (scaled like SoldierPreviewInput). For drawing only.
    simd::float4x4 cameraWorldAfterMouse(float mouseX,float mouseY) const;
    // Actual selected Camera IObject pose, before presentation shake/mode.
    simd::float4x4 cameraObjectWorld() const;
    const SoldierLook& look() const;
    SoldierRecoveryState& recoveryState();
    const SoldierRecoveryState& recoveryState() const;
    void visualUpdate(float seconds); // Original separate display-frame clock.
    // Authoritative collision refresh calls handleVisualUpdate directly even
    // when the ordinary draw predicate rejected root flag2. No frame dt write.
    void forceVisualUpdate(float seconds);
    // Separate original hit skeleton: refreshed during normal update, after
    // pose camera interpolation and before the swimming/explosion tail.
    // The getter exposes the current visual skeleton after forced full-detail
    // visual callbacks. Assets and the getter's pose must outlive this preview.
    void configureProjectileGeometry(Vfs&,const SoldierVisualDefinition&,
        const std::function<const SkeletalPose&()>& visualPose);
    const SoldierVisualDefinition* soldierTemplate() const;
    const SoldierSkeletonCollision* projectileGeometry() const;
    // Replace only the external pose binding, preserving the collision clock,
    // retained bones and hit history of an object transferred across respawn.
    void rebindProjectileVisualPose(const std::function<const SkeletalPose&()>&);
    // Original handleFrameUpdate after drawing. Third-person and hidden-root
    // first-person instances advance here; visible first-person advances above.
    void finishAnimationFrame();
    void triggerCameraShake(const CameraShakeDefinition&);
    // Every shake this soldier was given (one per shot of its weapon or its vehicle gun), and how
    // hard the latest one kicks: read by rumble on iOS.
    size_t cameraShakeCount() const;
    float cameraShakeKick() const;
    void advanceCameraShake(float renderSeconds);
    M4 cameraShakeTransform() const;
    const CameraShakeInstance& cameraShakeState() const;
    const AnimationInstance* lowerAnimation() const;
    const AnimationInstance* upperAnimation() const;
    const AnimationInstance* overlayAnimation() const;
    void setFirstPersonAnimation(bool);
    bool firstPersonAnimation() const;
    void setAnimationRootVisible(bool);
    uint64_t visualResetSerial() const;
    uint64_t seatAnimationSerial() const;
    uint64_t ikClearSerial() const;
    bool pelvisAnimationDisabled() const;
    // Original authored SeatObject flags and animation names. Call after
    // attachment; an empty name resolves the BFSoldier template's default.
    void setSeatAnimation(uint32_t flags,const std::string& lower,const std::string& upper);
    void observeFaceAnimation(const std::function<void(const std::string&,const AnimationRandom&)>&);
    // Original constructor/enter/pickupKit/stopClimbing lifecycle reset.
    // Clears body clock history and restores FaceLook when no speech is queued.
    void resetDefaultAnimations();
    void observeBodyVisual(const std::function<void(float,const AnimationRandom&)>&);
    void observeBoundVisual(const std::function<void(float,const AnimationRandom&)>&);
    void configureSpeechAnimations(const std::map<unsigned,int>&);
    void speakAnimation(int handSign,const std::string& speechSymbols);
    // Names are supplied by original inventory selection. Empty raiseState
    // preserves the current upper state while changing the item.
    void setActiveItemAnimation(const std::string& item,const std::string& raiseState={});
    void setUpperWeaponAnimation(const std::string& state);
    // BFSoldier message9 post-forward producer. Caller has checked the
    // selected FireArms::startedReloading exact timer equality.
    void triggerReloadAnimation();
    void setItemReady(bool);
    // Input tail (0xd90a8), after stance/turning and before ordinary update.
    // The boolean is the filtered jump action with no ladder object (+0x3d8).
    void observeHandWeaponInput(const std::function<void(unsigned,bool)>&);
    // Original pre-clock state lookup, dispatched after both soldier clocks.
    void observeWeaponAnimation(const std::function<void(const std::string&,const std::string&,const AnimationRandom&)>&);
    void observeWeaponVisual(const std::function<void(const std::string&,float,const AnimationRandom&)>&);
    uint32_t nextAnimationRandom();
    uint64_t visualFrames() const;
    const AnimationInstance* parachuteAnimation() const;
    bool parachuteOpen() const;
    bool openCarriedParachute();
    void configureParachute(const std::string& commonSoldierData);
    unsigned pose() const;
    float footOffsetY() const;
    V3 cameraOffset() const; // Body-relative offset; cameraWorld includes rotation.
    // AIObject's SoldierPose enum1/2/3 maps to the original authored template
    // standing/crouched/prone offsets, before the live camera interpolation.
    V3 aiPoseCameraPosition(int originalPose) const;
    size_t jumps() const;
    const RootSoldierFrame& state() const;
    uint32_t frames() const;
    size_t objectContacts() const;
    size_t terrainContacts() const;
    // Original ResponsePhysics observation, not the Soldier grounded flag.
    bool responseIntersectsTerrain(V3& worldIntersectionPoint)const;
    size_t vehicleContacts() const;
    void configureObstacles(const std::string& commonSoldierData);
    void configureHealth(const std::string&,const DamageMaterials&);
    bool healthEnabled() const;
    void markCreditedDeath();
    unsigned deathScoreEvent()const; // GameServer::killPlayer: Death or DeathNoMessage.
    bool dead() const;
    bool removed() const;
    void removeDestroyed();
    // BObject::destroy disables immediately; ObjectManager retires it after
    // normal updates. The native carrier remains address-stable until respawn.
    // The returned completion is harmless after this life is replaced/deleted.
    std::function<void()> requestObjectDestruction();
    bool objectDestructionComplete() const;
    void damage(float amount,bool collision=false);
    void configureEaglePlayer(std::function<void(bool)> playVoice);
    bool takeEagleArmor(unsigned points,float absorption);
    unsigned eagleArmor()const;
    float eagleVestAbsorption()const;
    bool hasEagleMovementInput()const;
    unsigned eagleWaterOrFallPose()const;
    double eagleDeathSeconds()const;
    void heal(float amount);
    void triggerRefillAmmoSound();
    void damageAt(float amount,V3 worldPoint,const std::function<void()>& onDestroyed={},bool fromCollision=false);
    // Original GameServer feedback precedes handleDamage/Armor subtraction.
    // The actual object identity remains valid across pinned facade aliases.
    void observeDamage(const std::function<void(const ObjectNode&,float,V3,float)>&);
    void observeSceneryContact(std::function<void(uint64_t)> callback);
    void observeObstacle(const std::function<void(uint64_t,M4)>&);
    // Fresh root only: spawnPlayer's post-Kit position/velocity writes.
    // Preserves the factory-created animation, health and visual bindings.
    void finishRootSpawn(V3 position,V3 inheritedVelocity);
    void finishParatrooperSpawn();
    // Same original parachute action also used when reSpawnPlayer moves a living soldier.
    void enterParatrooperSpawn();
    void beginSeatLaunch(float acceleration,float burnSeconds,float openBy);
    // Battle Royale's way out of the plane: the paratrooper spawn without its canopy, falling with the plane's own speed.
    // Until somebody says he has landed, a bot keeps his hands off the canopy and is not walked along the ground.
    void jumpOut(V3 velocity);
    void landed();
    void lookUp(float degrees); // or down, below nothing
    bool jumping()const;
    bool falling()const; // through the air with the canopy still packed
    V3 fallVelocity()const;
    // Turns the way he drifts towards a wish (metres a second over the ground), so much of the difference each step.
    void steerFall(simd::float2 wish,float share);
    void relocateLiving(const M4&);
    void restoreReplayRootPosition(V3);
    void respawn(M4 world,V3 inheritedVelocity);
    // Preserve the actual previous dead object (including parent and clocks),
    // replacing only this stable local carrier with a fresh life. Null for an
    // inert initial-spawn/already removed/live fixture. Rebind retained visual
    // and audio callbacks before its next normal/visual update. Deferred
    // destruction completion remains attached to the original object.
    std::unique_ptr<SoldierPreview> respawnRetaining(M4 world,V3 inheritedVelocity);
    // Inert native carrier for the original no-soldier, before-first-spawn state.
    void awaitInitialSpawn();
    void addExplosionAcceleration(V3,double worldTime);
    void setWorldTime(double);
    void observeDeath(const std::function<void()>&);
    void configureSounds(const SoldierSoundProfile&,const std::function<void(const SoldierSoundSelection&)>&);
    void rebindSoundSink(const std::function<void(const SoldierSoundSelection&)>&);
    unsigned rawSoundTrigger() const;
    // Callback supplies original notification values, before impulse scaling.
    void landAfterCollision(V3 normal);
    void collisionDamage(const ObjectContact&,uint64_t other,std::optional<V3> attackerVelocity={},CollisionDamageSource source={});
    size_t obstacleContacts() const;
    size_t obstacleDamageEvents() const;
    const ArmorState* obstacleArmor() const;
    ArmorState* obstacleArmor();
    // Actual retained PhysicsNode mass, shared by contacts and AI consumers.
    float collisionMass() const;
    // Original PhysicsNode virtuals +d4/+d8. The ordinary Soldier retains
    // this concrete node for its entire object life, including its corpse.
    // These only write its sleep counter: they do not disable the IObject,
    // clear velocity/forces, advance a timer, or alter a parent vehicle.
    void setPhysicsAwake();
    void setPhysicsSleepiness(int);
    const std::string& stoppedReason() const;
private:
    explicit SoldierPreview(std::shared_ptr<Impl>);
    friend class net::SoldierMotionReceiver150;
    RootSoldierFrame& collisionFrame();
    const SoldierCollisionPoints& collisionPoints() const;
    CollisionObjectState collisionState() const;
    uint32_t collisionStamp() const;
    void noteVehicleContacts(size_t);
    void vehicleLadderContact(const std::shared_ptr<const SoldierLadderGeometry>&,unsigned material);
    bool exitedVehicle(const ObjectNode&) const;
};
}
