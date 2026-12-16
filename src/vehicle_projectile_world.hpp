// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "vehicle_weapons.hpp"
#include "vehicle_weapon_presentation.hpp"
#include "projectile_contacts.hpp"
#include "gameplay_audio.hpp"
#include "passive_vehicle_physics.hpp"
#include "soldier_spotting.hpp"
namespace bf {
class SoldierVehicleContacts;
class ObjectIdentityRegistry;
struct ModProjectileProfile {
    float ground=0,air=0,lifetimeScale=1;
    bool lockedActor=false,hostileOnly=false,linearOnly=false;
    int shooterTeam=0;
    std::optional<uint32_t> shooterRoot,targetId;
    std::string impactProfile;
    bool aircraftOnly=false;
};
enum class ModWeaponStation { Hand, Aircraft, Other };
struct ModWeaponLockRules {
    float seconds=0,screenRadius=0,rangeScale=1;
    bool requireScope=false,requireLockToFire=false;
    std::string lifetimeProjectile;
    bool aircraftOnly=false;
};
struct ModWeaponLock {
    bool equipped=false,acquired=false;
    float progress=0;
    std::optional<uint32_t> targetId;
    V3 targetPosition={};
};

struct ModRunningEngine {
    ObjectNode* component=nullptr;
    bool usesAirSetting=false;
    std::optional<uint32_t> rootId;
    int team=0;
    bool aircraftTarget=false;
};
class VehicleProjectileWorld {
    struct Entry;
    ObjectIdentityRegistry* identities=nullptr;
    const VehicleWeaponCatalog& catalog;
    const Terrain& terrain;
    const ContactMaterials& materials;
    VehicleStaticContacts* scenery=nullptr;
    SoldierVehicleContacts* vehicles=nullptr;
    std::vector<std::unique_ptr<Entry>> entries;
    struct Pool {const VehicleProjectileDefinition* definition=nullptr;std::vector<Entry*> slots;size_t next=0;uint64_t lastScout=0;};
    struct Message {
        Entry* entry=nullptr;float deadline=0;uint32_t kind=0;uint64_t order=0;
        uint64_t owner=0;std::function<void()> callback;
    };
    struct MessageTarget {Entry* entry=nullptr;uint64_t owner=0;};
    struct Destruction {MessageTarget target;std::function<void()> callback;};
    std::map<uint64_t,Pool> pools;
    std::vector<ScoutCamera> scoutCameras_;
    std::vector<Message> messages;
    std::vector<MessageTarget> canceledMessages;
    std::vector<Destruction> pendingDestruction;
    unsigned eagleTickFraction=0;
    uint64_t eagleTotalTicks=0;
    uint64_t nextMessage=0;
    ParticleRandom constantRandom;
    ParticleRandom* sharedRandom=nullptr;
    float messageClock=0;
    uint64_t nextIdentity=uint64_t(1)<<63;
    GridSegmentSortState segmentSort;
    static ObjectNode& root(Entry&);
    M4 pose(const Entry&) const;
    V3 velocity(const Entry&) const;
    Entry& create(const VehicleProjectileDefinition&,const M4&,bool pooled);
    void activate(Entry&,V3 effectVelocity,double renderTimer,double simulationWorldTime);
    void stopPresentation(Entry&);
    void post(Entry&,float delay,uint32_t message);
    void cancelMessages(MessageTarget);
    void destroyMessages();
    void destroyObjects();
    void reset(Entry&);
    void detonate(Entry&);
    void childEffects(Entry&,VehicleWeaponEvent::Kind);
    void removeChildSpawners(Entry&);
    bool collision(Entry&,const PointProjectileHit&,VehicleDynamics*,size_t,bool,bool=false,bool=false);
public:
    VehicleProjectileWorld(const VehicleWeaponCatalog&,const Terrain&,const ContactMaterials&,ParticleRandom* sharedRandom=nullptr,ObjectIdentityRegistry* identities=nullptr);
    ~VehicleProjectileWorld();
    ObjectIdentityRegistry* objectRegistry()const{return identities;}
    void configureWorld(VehicleStaticContacts*,SoldierVehicleContacts*);
    // Nametags uses the same flag0x200 line query as scout placement, followed
    // by the terrain false-mode query. The returned identity remains borrowed.
    ObjectNode* nameTagTarget(const M4& cameraWorld,float range,const ObjectNode* observer=nullptr,bool* unobstructed=nullptr);
    // ObjectSpawner::init/destroy registration for independently updated
    // child components. Graph storage remains stable until removal returns.
    std::function<void(uint64_t,const VehicleModel&,VehicleCollisionGraph&)> childSpawnersCreated;
    std::function<void(uint64_t)> childSpawnersRemoved;
    std::function<std::optional<ModProjectileProfile>(const std::string& projectile)> modProjectileProfile;
    std::function<std::optional<float>(const std::string& profile,const VehicleNode& root)> modDirectHitFraction;
    // A local mod can select BFV's game-object behavior at birth. All candidates
    // originate in the current host's vehicle world and use its live game poses.
    std::function<std::vector<ModRunningEngine>()> modRunningEngines;
    std::function<std::optional<ModWeaponLockRules>(const std::string&,ModWeaponStation)> modWeaponLockRules;
    std::function<void(ModProjectileProfile&,int,const VehicleWeaponShot&)> bindModLaunch;
    static void updateModControlledPco(VehicleDynamics&,const ModProjectileProfile&,const std::vector<ModRunningEngine>&);
    // BasicPhysicsSystem constructor wind is zero; the shared provider can
    // replace it before the next physics phase. Point drag samples it live.
    V3 wind={0,0,0};
    // FireArms::initProjectilePool, local authoritative branch. Call during
    // weapon construction, before activation, using a stable weapon identity.
    // Slots retain original registration order and are reused round-robin.
    size_t prepareWeaponPool(uint64_t weaponOwner,const VehicleWeaponDefinition&);
    struct AiInitialization {
        uint64_t identity=0;
        float mass=1,boundingRadius=0,drag=0,gravityModifier=0;
        int material=-1;
    };
    // WeaponFireArm::init constructs a separate temporary Projectile (even
    // for a networkable template), initializes/activates it, reads physics and
    // geometry, then queues original destruction. This uses the SAME effects,
    // RNG and normal-phase deletion queues as actual firing. Empty projectile
    // is the original unresolved-template branch; unsupported data rejects.
    std::optional<AiInitialization> initializeAiWeaponProjectile(const VehicleWeaponDefinition&,
        double renderTimer,double simulationWorldTime);
    // FireArms::detonateProjectiles walks this weapon's retained pool in slot
    // order. Selection/readiness and the soldier's cached template checks are
    // performed by the caller before this original FireArms operation.
    void detonateWeaponPool(uint64_t weaponOwner);
    void queueEagleDetonation(uint64_t weaponOwner);
    unsigned liveOwnedProjectiles(uint64_t weaponOwner) const;
    // Local authoritative FireArms::placeScoutCamera. The caller has already
    // passed original non-null-player/hand input gates. The fire-matrix getter
    // runs AFTER projectile activation, matching the original virtual call.
    uint64_t placeScoutCamera(uint64_t weaponOwner,const VehicleWeaponDefinition&,
        const std::function<M4()>& fireWorld,ObjectNode* ownerSoldier,int player,int team,
        double renderTimer,double simulationWorldTime,const ScoutCameraQueries* queries=nullptr);
    // Game list order is newest registration first. A miss leaves its active
    // pooled projectile outside this list; reset/destruction removes an entry.
    const std::vector<ScoutCamera>& scoutCameras() const{return scoutCameras_;}
    std::vector<ScoutCamera> scoutCameras(double worldTime) const;
    std::optional<V3> objectPosition(uint64_t identity) const;
    std::function<void(const ScoutCamera&)> scoutPlaced;
    std::function<void(uint64_t)> scoutRemoved;
    struct ProjectileObject {
        uint64_t identity=0;
        const VehicleProjectileDefinition* definition=nullptr;
        ObjectNode* object=nullptr;
        std::optional<int> firingPlayer;
        std::optional<uint32_t> objectId;
        const VehicleWeaponDefinition* firingWeapon=nullptr;
        float activationWorldTime=0;
        std::string damageTemplate;
        std::optional<uint32_t> modLockedActor;
        std::string modImpactProfile;
        VehicleDynamics* proximityTarget=nullptr; // Borrowed during the synchronous detonation callback.
        DamageAttribution damageSource(double worldTime) const{
            const float delay=definition->timeToRemoveTK;
            return {firingPlayer.value_or(-1),firingWeapon!=nullptr,delay==-1.f||worldTime-double(activationWorldTime)<delay,
                damageTemplate};
        }
    };
    // Enrich an existing original-order grid result; never append a separate
    // projectile list to the repair query or sort its candidates.
    std::optional<ProjectileObject> projectileForRoot(const ObjectNode&);
    // RepairPack calls resetProjectile after its optional ammo refund.
    bool resetProjectile(uint64_t identity);
    // ObjectManager's authored addToProjectileList map, in object-ID order.
    // It is distinct from the collision grid and ordinary active objects.
    std::vector<ProjectileObject> listedProjectiles();
    // FireArms destruction, not item deselection or soldier death. Original
    // releaseProjectilePool destroys every slot, including active projectiles.
    // They become inactive immediately; removal occurs in updateNormal's
    // original destruction phase, after ordinary updates and before messages.
    void releaseWeaponPool(uint64_t weaponOwner);
    // Other recovered ObjectManager messages (for example dropped Kit expiry)
    // share the same float clock and equal-deadline posting order as projectiles.
    // A callback is removed before invocation; it may post/cancel messages or
    // release a pool. Owner IDs are scoped independently from projectile IDs.
    void scheduleObjectMessage(uint64_t owner,float delay,std::function<void()>);
    // removeAllMessagesTo queues cancellation until the next destruction
    // phase; it does not interrupt an already-running checkMessages pass.
    void cancelObjectMessages(uint64_t owner);
    // GameServer::destroyObject queues the object's actual destructor. The
    // callback may release owned weapon pools; those are drained in the same
    // destruction phase, preserving original recursive queue ordering.
    void deferObjectDestruction(uint64_t owner,std::function<void()>);
    // Native timer value is supplied at activation, matching the original
    // float snapshot. Lifetime uses the separate fixed-step manager clock.
    uint64_t spawn(const VehicleProjectileDefinition&,const VehicleWeaponShot&,ObjectNode* ownerSoldier,double renderTimer,
        std::optional<double> simulationWorldTime={},std::optional<uint64_t> weaponOwner={},
        std::optional<int> firingPlayer={});
    // startEndEffect's own/ancestor Armor material lookup. A value of -1 is
    // meaningful (no previous contact); nullopt selects the authored effect.
    std::optional<int> endEffectMaterial(uint64_t projectile);
    // Ordinary object updates (tracer/wing), then checkMessages(dt). Both
    // precede physics and world response in the original client/server frame.
    void updateNormal(float seconds,double renderTimer,std::optional<double> simulationWorldTime={});
    void integrate();
    // Active full-response roots only; used to merge with ordinary emitted
    // objects in their shared response-registration order.
    std::vector<VehicleDynamics*> activeResponseBodies() const;
    // ResponseManager walks point gather, ordinary gather, point solve,
    // ordinary solve. Each list is in registration order (pushBackOnList).
    void gatherPoints();
    void gatherBodies();
    void solvePoints();
    void solveBodies();
    // Convenience for isolated fixtures without other ordinary world bodies.
    void gatherWorld();
    void solveWorld();
    void finishFrame();
    void clear();
    size_t activeCount() const;
    std::vector<VehicleProjectileVisual> visuals(bool inFlightOnly=false) const;
    using EngineSound=VehicleProjectileEngineSound;
    // Dynamic authored Engine sound owners, in object construction order.
    // Sample after updateNormal, before physics mutates submerged RPM; audio
    // projection may refresh the transform later without resampling controls.
    // Missing prior owners have been destroyed/reset, not stopped for reuse.
    std::vector<EngineSound> engineSounds() const;
    std::function<void(const VehicleWeaponEvent&)> event;
    std::function<void(const GameplaySoundEvent&)> soundEvent;
    std::function<void(uint64_t,const VehicleProjectileDefinition&,V3 launchPosition,ObjectNode& sourceRoot,
        const PointProjectileHit&,VehicleDynamics* target,size_t targetNode,bool objectHit)> impact;
    // Separate from collision: end effect, secondary-material blast, then the
    // projectile world's reset (immediate, or message24 after .2f for a pooled
    // local networkable component). No packet networking is implemented.
    std::function<void(uint64_t,const VehicleProjectileDefinition&,ObjectNode&)> detonation;
    // Isolated worlds may provide original-order candidates explicitly. The
    // live path queries configureWorld's vehicle root grid and physical state.
    std::function<std::vector<VehicleProjectileProximityTarget>(const CollisionCandidateRequest&)> proximityCandidates;
    // AICollisionHandler receives the native object, including its stable ObjectManager ID.
    std::function<void(const ProjectileObject&)> aiFired,aiTimeout;
    // PointResponse resolves the firing player's CURRENT controlled-object
    // root for soldier exclusion at query time, never the launch soldier.
    // Null means that player no longer exists. Remote history is separate.
    // Capture affiliation on activation, before the owner can leave or switch teams.
    std::function<int(int player)> firingTeam;
    std::vector<V3> friendlyMinePositions(int team)const;
    std::function<ObjectNode*(int player)> controlledObjectForPlayer;
    std::function<const VehicleDynamics*(uint64_t weaponOwner)> importedWeaponVehicle;
    std::function<void(unsigned,V3,V3)> importedRocketSmoke;
    std::function<void(const ProjectileObject&,uint64_t,V3,V3)> eagleHandEmitter;
    // Optional fixture/custom-world override. By default configureWorld's
    // adapters provide recovered segment culling, sorting and pair gates.
    std::function<void(const PointProjectileFrame&,ObjectNode& sourceRoot,ObjectNode* controlledObject,
        uint32_t groups,PointProjectileContacts&)> pointCandidates;
};
}
