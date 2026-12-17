// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "vehicle_winch.hpp"
#include "willy_ground_physics.hpp"
#include "passive_vehicle_physics.hpp"
#include "vehicle_seat.hpp"
#include "vehicle_sonar.hpp"
#include "soldier_preview.hpp"
#include "simulation_timing.hpp"
#include "soldier_lifecycle.hpp"
#include "ai_server_spawn_transaction.hpp"
#include "ai_plane_control.hpp"
#include "spawn_menu_state.hpp"
#include "soldier_vehicle_contacts.hpp"
#include "combat_area.hpp"
#include "vehicle_weapon_presentation.hpp"
#include "vehicle_hud_state.hpp"
#include "damage_hud.hpp"
#include "vehicle_entry.hpp"
#include "object_spawner_hold.hpp"
#include "land_sea_controls.hpp"
#include "soldier_inventory.hpp"
#include "weapon_selection.hpp"
#include "soldier_spotting.hpp"
#include "artillery_spotting.hpp"
#include "artillery_hud.hpp"
#include "supply_depot.hpp"
#include "conquest.hpp"
#include "player_ownership.hpp"
#include "player_action.hpp"
#include "vehicle_projectile_world.hpp"
#include "object_identity_registry.hpp"
#include <algorithm>
#include <set>
namespace bf {
class AiServerPlacedSpawnWorld;
class ParticleRandom;
class ParticleScene;
class EmittedObjectWorld;
class SceneAnimation;
class ConquestFlagObject;
struct VehicleWeaponCatalog;
struct GameplaySoundEvent;
struct ProjectileImpactPlan;
struct SoldierRepairParameters;
struct RepairResult;
struct RepairUser;
struct RepairTarget;
struct VehicleRadarInput;
struct ModVehiclePresentation {
    std::string launchEffect,wreckEffect;
    float launchAcceleration=0,burnSeconds=0,openBy=0;
};
struct ModItemPlacement {
    std::string vehicleTemplate;
    V3 rootOffset{};
    float vehicleCheckDepth=0,pickupRadius=0,worldHeightOffset=0;
    std::string supportMeshNode;
};
struct IndependentPlayerSpawnProviders {
    // Must construct the requested authored root and bind its health, body,
    // animation and hit-skeleton providers. Null means creation failed.
    std::function<std::unique_ptr<SoldierPreview>(const IndependentSoldierSpawn&)> create;
    // Original shared rand(), called once only after active points exist.
    AnimationRandom random;
    // Required actual server notification consumer. Full AI manager alive
    // requires its original behavior/Information providers, never a fake ID.
    std::function<void(SoldierPlayerOwner&)> spawned;
    // Root AI setSide during BFSoldier::enter, after actual actor assignment
    // and before alive publication/Kit construction. Absent for non-AI roots.
    std::function<void(SoldierPlayerOwner&)> entered;
};
struct JeepLiveInput {
    SoldierPreviewInput soldier;
    bool use=false,freeLook=false,fire=false,altFire=false,reload=false;
    // One-shot c_PIMenuSelect1..9; zero means no position request.
    int seat=0;
    AircraftInput aircraft;
    VehicleTurretInput landSea; // Sampled LandSea channels for ship providers.
    void sampleVehicleButtons(VehicleTurretInput&) const;
    bool nextItem=false,previousItem=false;
    bool usePressed=false,cancelPilotUse=false;
    bool pickup=false; // c_PIPickUp (channel25); held input keeps the player cooldown.
    RoyaleAsk royale; // Battle Royale: what he wants of his pack, or of what lies before him
};
struct SoldierDroppedKitVisual {
    uint64_t identity=0;
    const SoldierKitDefinition* definition=nullptr;
    M4 world=matrix_identity_float4x4;
};
// Single local soldier with shared land, aircraft, ship and stationary controls.
// Mesh contacts, vehicle Armor, water forces and deferred vehicle blasts share
// the recovered frame order with local soldier damage, death and respawn.
// Willy passenger ownership is retained separately from root vehicle control.
class JeepLiveWorld {
    // Declared before physics owners so their immutable model references outlive destruction.
    unsigned ownedBundleVariantOrdinal=originalInitialBundleVariantOrdinal;
    unsigned* bundleVariantOrdinal=&ownedBundleVariantOrdinal;
    std::vector<std::unique_ptr<VehicleModel>> materializedVehicleModels;

    friend class AiServerInfantryFrame;
    friend class AiHostedBotLives;
    friend class AiServerVehicleFrame;
    friend class AiServerPlacedSpawnWorld;
    friend VehicleRadarInput vehicleRadarInput(JeepLiveWorld&);
    friend std::vector<VehicleHudSeat> vehicleHudSeatSnapshot(const JeepLiveWorld&,
        const std::function<std::string(int)>&);
public:
    // GameServer deferred object-deletion queue shared by hosted and local actors.
    void deferObjectRemoval(uint64_t owner,std::function<void()>);
    struct Jeep {
        struct Position {
            VehiclePosition definition;
            VehicleSeatCamera& camera;
            VehicleExit exit;
            Position(VehiclePosition d,const VehicleModel& model,VehicleDynamics& body):definition(d),camera(body.cameraStates.at(d.camera)),exit(VehicleExit::load(model.nodes[d.owner])){}
        };
        size_t modelIndex;
        WillyGroundPhysics physics;
        std::vector<Position> positions;
        explicit Jeep(size_t,const VehicleModels&,const Terrain&,const ContactMaterials&);
        Jeep(size_t,const VehicleModel&,const std::map<std::string,Mesh>&,const Terrain&,const ContactMaterials&);
    };
    struct Plane {
        size_t modelIndex;
        PassiveVehiclePhysics& physics;
        std::vector<Jeep::Position> positions;
        Plane(size_t,const VehicleModels&,PassiveVehiclePhysics&);
        Plane(size_t,const VehicleModel&,PassiveVehiclePhysics&);
    };
    struct Mount {
        size_t modelIndex;
        PassiveVehiclePhysics& physics;
        std::vector<Jeep::Position> positions;
        Mount(size_t,const VehicleModels&,PassiveVehiclePhysics&);
        Mount(size_t,const VehicleModel&,PassiveVehiclePhysics&);
    };
    std::vector<std::unique_ptr<Mount>> mounts;
    std::vector<std::unique_ptr<Jeep>> jeeps;
    std::vector<std::unique_ptr<Plane>> planes;
    JeepLiveWorld(const VehicleModels&,const Terrain&,const Scene&,const ContactMaterials&,const DamageMaterials* damage=nullptr,unsigned* sharedBundleVariantOrdinal=nullptr);
    ~JeepLiveWorld();
    // The immutable catalog must outlive this world and its active projectiles.
    // sharedEffectsRandom must also outlive the world; nonconstant projectile
    // lifetime uses the same ref2::Rand stream as ParticleScene, not sound rand.
    void configureWeapons(const VehicleWeaponCatalog&,const AnimationRandom&,const std::function<double()>& exactTime,ParticleRandom* sharedEffectsRandom=nullptr,ObjectIdentityRegistry* projectileIdentities=nullptr);
    VehicleProjectileWorld& weaponProjectiles();
    std::vector<V3> friendlyMinePositions() const;
    const ModWeaponLock& modWeaponLock() const;
    std::function<void(const VehicleProjectileWorld::ProjectileObject&,ObjectNode*,const ProjectileImpactPlan&,bool)> aiProjectileImpact;
    // Original IWeapon template initialization uses this same world manager
    // and its normal deferred destruction queue, never a parallel projectile.
    std::optional<VehicleProjectileWorld::AiInitialization> initializeAiWeaponProjectile(
        const VehicleWeaponDefinition&,double aiTime);
    // Bind before roster deployment. Kits and pooled items share the listen-server scene,
    // pickup query and lifetime queue; each bot retains its own hand and firing statistics.
    void bindHostedKitWorld(JeepLiveWorld&);
    void suspendIndependentHand(SoldierPlayerOwner&);
    void unbindHostedKitWorld(const SoldierPlayerOwners&);
    void configureSoldierInventory(const SoldierInventoryCatalog&,const std::string& commonSoldierData);
    // Establish actual local ownership before constructing/equipping its Kit.
    // The frame path also binds this object; no simulation/input is advanced.
    void bindLocalSoldierObject(SoldierPreview&);
    // Authored static and vehicle SupplyDepot objects; enabled by configureWeapons with
    // the caller's shared random stream, or explicitly for a health-only world.
    void configureSupplies(const AnimationRandom&);
    // Scene animation must outlive the world; update once in the normal
    // object phase, before physics/grid/collision queries.
    void configureSceneAnimation(SceneAnimation& value){sceneAnimation=&value;}
    SupplyHudState supplyHud() const;
    void chooseSoldierKit(const std::string&);
    // Call before forced vehicle exit: killPlayer compares the controlled
    // object with the soldier to choose retained versus destroyed dropped kit.
    void dropSoldierKit(bool controlledObjectDiffers);
    void clearRoundKits();
    float soldierKitReach=0; // more than the original's 1.1 m where a match lives by finding kits
    // Lays a fresh kit on the ground at this place, for anybody to take. It stays until the round ends.
    void placeSoldierKit(const std::string& kit,V3 place,float heading,bool exactly=false);
    // Battle Royale. What a soldier carries is put together from single things, whole each time it changes; false while
    // his hands are busy. Things lie on the floor where they are put, for whoever the match gives them to.
    bool equipSoldierPack(SoldierPlayerOwner&,const SoldierPack&);
    uint64_t layThing(const std::string& key,V3 place,float heading); // 0 if there is no such thing
    void removeSoldierKit(uint64_t identity);
    const SoldierInventoryCatalog* soldierInventoryCatalog() const;
    // A hit on a soldier before it reaches him: what gets through. hitHead holds while a bullet to the head is dealt.
    std::function<float(const SoldierPlayerOwner&,float amount,bool head)> soldierArmour;
    bool hitHead=false;
    size_t retainedSoldierKits() const;
    std::vector<SoldierDroppedKitVisual> droppedSoldierKits() const;
    const std::vector<std::string>& soldierWeaponIcons() const;
    SoldierInventory* soldierInventory();
    const SoldierInventory* soldierInventory() const;
    const WeaponSelection* soldierWeaponSelection() const;
    WeaponSelection* soldierWeaponSelection();
    bool soldierWeaponAnimationReady() const;
    std::array<float,2> soldierRecoilInput(unsigned pose);
    void setSoldierWeaponWorld(std::optional<M4>);
    // Actual HandheldModel root in soldier-local space, after bone binding.
    // Clearing presentation does not clear the item's persistent object pose.
    void setSoldierWeaponRelative(const M4&);
    // After actual skeleton and vehicle transforms are sampled, resolve the
    // composite muzzle children without advancing emitters or weapon state.
    void refreshWeaponVisualPoses();
    void refreshSoldierWeaponVisualPose(const SoldierPlayerOwner&);
    // The renderer supplies its actual world FOV before equipping a kit.
    void configureSoldierView(float fieldOfView);
    const WeaponZoomView* soldierZoomView() const;
    void finishSoldierWeaponFrame(float seconds);
    RepairResult useSoldierRepairPack(SoldierPreview&,const SoldierRepairParameters&);
    void shutdownWeapons();
    // Definitions outlive this world, like the borrowed weapon catalog.
    void configureCameraShakes(const CameraShakeDefinitions& value){cameraShakes=&value;}
    void finishCameraFrame(float renderSeconds);
    std::vector<VehicleProjectileVisual> projectileVisuals(bool inFlightOnly=false) const;
    std::vector<VehicleProjectileEngineSound> projectileEngineSounds() const;
    std::vector<VehicleWeaponDummyVisual> weaponDummyVisuals() const;
    void appendImportedBlastSprites(std::vector<ParticleSprite>& sprites,const M4& camera) const;
    std::vector<ScoutCamera> scoutCameras() const;
    bool artilleryCamerasAvailable() const;
    bool artilleryScopeActive() const;
    const ArtillerySelection& artillerySelection() const{return artillerySelection_;}
    // Original menu paint phase, once per displayed frame before read-only UI
    // snapshots. The actual camera pose advances in cameraWorld(renderSeconds).
    void updateArtilleryHud();
    std::optional<ArtilleryHudInput> artilleryHudInput() const;
    // Setup's held primary branch, after chooser confirmation and before
    // alternate camera selection. Records the last HUD values, not new aim.
    std::function<void()> artilleryAimRecorded;
    std::function<void(bool)> artilleryScopeChanged;
    // BfMenu local notification: caller supplies localized team text and
    // original Radio::sendRadioMessage(59) delivery.
    std::function<void()> scoutCameraPlaced;
    std::optional<int> weaponAmmo(size_t model,const std::string& weapon) const;
    std::optional<float> weaponHudDeviation() const;
    std::vector<VehicleWeaponHudSample> weaponHudSamples() const;
    VehicleWeaponHudSample soldierWeaponHudSample() const;
    RecoveryHudView soldierRecoveryHud() const;
    size_t weaponShots() const;
    bool supportsIndependentVehicleWeapons(const VehicleCollisionGraph&,size_t station) const;
    bool mountedWeaponForwardsControlMessage(const VehicleCollisionGraph&,size_t node) const;
    unsigned refillMountedWeapon(const VehicleCollisionGraph&,size_t node,unsigned amount,SoldierPreview* occupant);
    VehicleWeaponState* mountedFirearm(const VehicleCollisionGraph&,size_t node) const;
    void inputIndependentVehicleWeapons(SoldierPlayerOwner&,VehicleCollisionGraph&,size_t station,
        const M4& camera,std::optional<uint32_t> actionIndex);
    size_t projectileImpacts() const;
    std::function<void(const VehicleWeaponEvent&)> weaponEvent;
    const ModItemPlacement* itemPlacement(const std::string& item,const std::string& projectile);
    std::function<std::optional<ModItemPlacement>(const std::string& item,const std::string& projectile)> itemDeploy;
    std::function<void(const GameplaySoundEvent&)> weaponSound;
    std::function<void(size_t,unsigned,V3)> eagleHullSound;
    void eagleHullDestroyed(size_t model);
    std::optional<M4> sonarSoundPose(uint64_t owner)const;
    // How much of the current 1/30 second simulation step has passed, for drawing.
    float stepPart() const {return float(std::clamp((elapsed-cadence.last())*30,0.,1.));}
    // Standing on something that moves, such as a ship's deck.
    bool onMovingVehicle(const SoldierPreview&) const;
    // The moving vehicle a soldier stands on (not seated in), by model index.
    std::optional<size_t> standingOnModel(const SoldierPreview&) const;
    // A ship: soldiers walk about on its deck.
    bool modelIsShip(size_t model) const;
    bool modelIsAircraft(size_t model) const; // planes and helicopters (the clouds' holes)
    // In a seat the game marks as inside (not its "seat is outside" flag, nor a gun with no seat): a
    // cockpit, a tank's inside. The rain is muffled there.
    bool closedSeat() const;
    bool driving() const{return driver.has_value()||pilot.has_value()||mounted.has_value();}
    bool inLandOrWaterVehicle() const{return driver.has_value();} // not a plane, not a mounted gun
    // Called once on the local authority's copy of pilot input before equipment consumes it.
    // Low mask bits correspond to yaw, pitch, roll and throttle in original PlayerInput order.
    std::function<void(const VehicleDynamics&,VehicleTurretInput&,uint8_t,float)> aircraftControlExtension;
    std::function<AiPilotRouteHandler(const std::string&)> botPilotRouteFactory;
    void setPropellerFactory(PassiveVehiclePhysics::PropellerFactory);
    bool piloting() const{return pilot.has_value();}
    ModVehiclePresentation modPresentation;
    void togglePilotLandingGear();
    bool pilotLowAltitudeWarning();
    const char* pilotGearNotice()const{return ticks-gearNoticeStart<60?gearNotice:nullptr;}
    bool isGuidedVehicle(size_t model) const{return guidedVehicleModels.count(model)!=0;}
    std::optional<bool> environmentSoundEnabled() const;
    bool boating() const{return mounted&&mounts[*mounted]->physics.ship();}
    std::optional<size_t> drivenModel() const;
    std::optional<size_t> occupiedControlNode() const;
    bool personalWeaponSeat() const;
    std::optional<VehicleControlMap> occupiedControlMap() const;
    std::optional<int> seatNumber() const;
    const SoldierPlayerOwner* mapVehicleOccupant(size_t model) const;
    M4 cameraWorld(float renderSeconds=0);
    M4 cameraObjectWorld() const;
    // For drawing: cameraWorld() as {the vehicle's root pose, the camera in the root's frame}, from the
    // hierarchy's relative poses, for a first-person seat whose camera sits still on the hull. Empty for
    // cameras that lag or swing in the world, and off the seat.
    std::optional<std::pair<M4,M4>> cameraAnchor();
    // HUD map uses the controlled PCO, independent of the selected view.
    M4 controlledObjectWorld(SoldierPreview&);
    void selectCamera(VehicleCameraCommand);
    bool firstPersonVehicleCamera() const;
    void updateVehicleCameraFov(float& current);
    VehicleCameraMode vehicleCameraMode() const{return occupiedCamera().viewMode();}
    void toggleOutsideHud();
    bool usesOutsideHud() const;
    const auto& winches() const{return winches_;}
    const VehicleWinch* controlledWinch() const;
    M4 modelWorld(size_t model,size_t node) const;
    VehicleDynamics& dynamics(size_t model) const{return *bodies.at(model);}
    size_t modelCount() const{return bodies.size();}
    std::optional<size_t> modelForObject(const ObjectNode&) const;
    const VehicleModel& modelDefinition(size_t model) const{return bodies.at(model)->graph.model;}
    std::function<void(size_t)> vehicleSpawned;
    std::function<void(size_t)> hostedVehicleCreated;
    // Canonical hosted BFPlayer adapters perform the same fake-exit/enter and
    // ordinary return sequence as the local owner, retaining actual services.
    std::function<void(SoldierPlayerOwner&,VehicleCollisionGraph&,bool)> hostedGuidedEnter;
    std::function<void(SoldierPlayerOwner&,bool)> hostedGuidedExit;
    std::function<void(SoldierPlayerOwner&)> hostedGuidedKill;
    std::function<void()> hostedVehicleRemovalPhase;
    // GameServer's occupied-entry fallback asks the bot manager to yield.
    // The ordinary AI Change decision and server exit still own the transition.
    std::function<void(SoldierPlayerOwner&,SoldierPlayerOwner&)> hostedVehicleRequest;
    void setVehicleSpawnerPopulation(int players){spawnerPlayers=players;}
    void configureVehicleSpawners(int maxPlayers=16,int playerCount=1);
    void setRootStepExtension(std::function<void(size_t,VehicleDynamics&,float)>);
    size_t vehicleRespawns() const{return vehicleSpawnCount;}
    void setVehicleSpawnerGroup(int group,int team,bool active);
    std::optional<size_t> latestVehicleForPlacement(size_t initial) const;
    M4 spawnWorld(const SoldierSpawnPoint&) const;
    std::optional<size_t> vehicleForSpawnPoint(const SoldierSpawnPoint&) const;
    bool modelRemoved(size_t model) const{return bodies.at(model)->removed();}
    void dropVehicleFromSpawner(size_t model){spawnerHolds.dropSpawnedObject(model);}
    // A hosted roster supplies the one vehicle simulation step. The local
    // soldier and its projectiles still collide against these bodies.
    std::function<void()> hostedVehicleStep;
    // clearWorld: registered AI players first, root PCO destruction afterwards.
    std::function<void()> hostedRoundPlayers;
    // The hosted roster appends its canonical players to the local server poll.
    std::function<void(std::vector<RespawnPlayer*>,const RespawnClock::SpawnAttempt&)> hostedSpawnPoll;
    // A match with rules of its own (royale_host.hpp): after every step of the world, and whom the dead watch.
    std::function<void(SoldierPreview&,const JeepLiveInput&)> roundRules;
    std::function<std::optional<M4>(float secondsDead)> watchCamera;
    std::function<void(float)> hostedPregameCountdown;
    RespawnClock& spawnClock(){return respawnClock;}
    std::function<std::vector<SoldierPreview*>()> hostedSoldiers;
    bool modelHeldBySpawner(size_t model) const{return spawnerHolds.holding(model);}
    bool modelDestroyed(size_t model,size_t node=0) const{return bodies.at(model)->destroyed(node);}
    uint8_t modelOpacity(size_t model,size_t node=0) const {auto* a=bodies.at(model)->armorFor(node);return a?a->opacity:255;}

    // Exact input samples; usable by both Cocoa and headless integration tests.
    void step(SoldierPreview&,const JeepLiveInput&);
    void update(double seconds,SoldierPreview&,const std::function<JeepLiveInput(bool driving)>&);
    uint32_t frames() const{return ticks;}
    uint64_t eagleWorldTick() const{return uint64_t(ticks)*91/75;}
    size_t collisionAssemblies() const{return collisions.assemblies();}
    size_t conquestCollisionObjects() const{return conquestObjects.size();}
    size_t vehiclePairContacts() const{return collisions.vehiclePairContacts();}
    size_t vehiclePairChecks() const{return collisions.vehiclePairChecks();}
    size_t vehicleExplosions() const{return explosions;}
    size_t blastDamageDeliveries() const{return blastDeliveries;}
    size_t pendingBlastDamage() const{return blastQueue.pending();}
    void configureLifecycle(SoldierSpawnCatalog,int team=2,
        std::optional<float> fixedRespawnDelay={});
    // Configure after the spawn catalog. Control points run in the rendered
    // object-frame phase; tickets/deaths stay in the fixed server phase.
    void configureConquest(ConquestCatalog,bool networkMode=false,std::optional<float> startDelay={});
    int serverGameStatus() const;
    bool hostedRotationDue()const{return endRoundRotationDue;}
    ConquestState* conquestState(){return conquest.get();}
    const ConquestState* conquestState() const{return conquest.get();}
    double roundWorldSeconds()const{return conquestWorldTime;}
    void advanceConquestFrame(float seconds);
    void advanceConquestTickets(SoldierPreview&,float seconds);
    void conquestPlayerDied();
    std::array<bool,3> conquestMapBlinkRequests(bool spawnInterface) const;
    std::function<void(std::vector<ConquestPlayer>&)> appendHostedConquestPlayers;
    // CPEnable/CPDisable call SetTeam before SetActive on every matching
    // ObjectSpawner. The latest binding is retained for late subscribers.
    struct ConquestSpawnerBinding {int team=0;bool active=false;};
    const std::map<int,ConquestSpawnerBinding>& conquestSpawnerBindings() const{return conquestSpawners;}
    std::function<void(int group,int team,bool active)> conquestSpawnerChanged;
    std::function<void(const ConquestControlPointDefinition&,const ConquestControlEvent&)> conquestControlChanged;
    // Original ScoreManager event numbers; dispatched at actual capture/death
    // producers. Presentation owns records, never inferred hit/kill attribution.
    std::function<void(int playerId,int team,unsigned event)> playerScored;
    std::function<void(int attacker,int victim,bool friendly,const std::string& weaponTemplate)> playerKilled;
    // The hosted server and client weapon worlds share the actual BFPlayer identities.
    // CreateGameMenu gives both direct-hit ratios the same slider value.
    // The server settings own the two separate splash ratios.
    struct FriendlyFire {float direct=1,soldierSplash=1,vehicleSplash=1;} friendlyFire;
    std::vector<const SoldierPlayerOwner*> hostedDamagePlayers;
    std::function<double()> hostedCollisionTime;
    std::function<void(int shooter)> playerHitIndication;
    std::function<void(int victim,const DamageHudEvent&)> playerDamageFeedback;
    std::function<bool(SoldierPreview&,float,V3,const DamageAttribution&,bool)> replayDamageFilter;
    std::function<void()> replayTickFinished;
    // Bind an actual actor once its owner is registered, including hosted actors.
    // Notifications resolve its object identity at delivery, never a facade alias.
    void bindSoldierDamageFeedback(SoldierPreview&);
    float localHitIndicationTime=0;
    void damageSoldier(SoldierPreview&,float amount,V3 point,DamageAttribution,bool fromCollision=false);
    void damageVehicle(VehicleDynamics&,size_t hitNode,float amount,V3 worldPoint,DamageAttribution,bool fromCollision=false);
    void configureCombatArea(CombatAreaSettings value){combatSettings=std::move(value);}
    const CombatAreaState& combatAreaState() const{return combatArea;}
    const CombatAreaSettings& combatAreaSettings() const{return combatSettings;}
    void beginInitialSpawn(SoldierPreview&);
    bool changeTeam(SoldierPreview&,int team);
    bool chooseSpawnGroup(int group);
    bool selectDeploymentTeam(SoldierPreview&,int team);
    bool deploymentTeamChosen() const{return automaticTeamChosen;}
    bool suicide(SoldierPreview&);
    std::vector<SpawnMenuGroup> spawnMenuGroups() const;
    int selectedSpawnGroup() const{return player.requestedGroup;}
    const RespawnPlayer& playerState() const{return player;}
    const SoldierPlayerOwners& playerOwners()const{return playerOwners_;}
    SoldierPlayerOwner& localPlayerOwner(){return *playerOwners_.find(player.id);}
    const SoldierPlayerOwner& localPlayerOwner()const{return *playerOwners_.find(player.id);}
    // This foundation retains actual independently supplied unspawned player
    // state. It does not activate AI or guess mode/spawn/action providers.
    SoldierPlayerOwner& registerUnspawnedPlayer(RespawnPlayer initial);
    // Explicit manager identity/pose admission. Original bot createPlayer uses
    // its supplied camera placement, not the human team's deployment camera.
    // This does not activate general FreeCamera physics/render/spectating.
    void admitIndependentPlayerCamera(int playerId,const PlayerFreeCameraDefinition&,const M4& creationWorld);
    bool playerFreeCameraObject(const ObjectNode&)const;
    void createIndependentSpawnKit(SoldierPlayerOwner&,const std::string&,std::optional<double> pickupTime={});
    void prepareIndependentPlayerKit(int playerId,const std::string& kitName);
    // Explicit native server integration, not an AI decision/spawn producer.
    // Caller has created the real soldier/Kit and published alive. The first
    // action is required; subsequent empty queue reads follow retail semantics.
    void activateIndependentRootPlayer(int playerId,PlayerAction firstAction);
    void configureIndependentPlayerSpawns(IndependentPlayerSpawnProviders);
    // Explicitly admits the shared Soldier pre-response culler/AI phase.
    // Every local/independent/retained actor must carry a supplied object ID.
    void enableSharedSoldierGridUpdates(){sharedSoldierGridUpdates=true;}
    // Explicit admission of an unspawned record to automatic server attempts.
    // Selection and first input come from a caller; no plan/kit is invented.
    void admitIndependentPlayerSpawns(int playerId,PlayerAction firstAction);
    void queueIndependentPlayerAction(int playerId,PlayerAction);
    bool independentRootPlayerActive(int playerId) const;
    ObjectNode* playerControlledObject(int playerId) const;
    std::optional<V3> playerObjectNameTagOffset(ObjectNode&) const;
    std::function<void(int)> independentPlayerDied;
    std::function<void(int,SoldierPreview&)> independentSoldierRetained;
    bool hasSpawnCatalog() const{return lifecycle;}
    SoldierSpawnCatalog& spawnCatalog(){return spawns;}
    const SoldierSpawnCatalog& spawnCatalog() const{return spawns;}
    size_t respawns() const{return respawnCount;}
    bool deathCameraActive() const{return deathCamera.active;}
    M4 playerCamera(SoldierPreview&);
    V3 clipFootCamera(V3 pivot,V3 eye);
    std::function<void(SoldierPreview&)> soldierSpawned;
    // Retained callback runs after old object transfer and before new-life
    // soldierSpawned. Removed callback runs before its actual native disposal.
    std::function<void(SoldierPreview&)> soldierRetained,soldierRemoved;
    // The external local facade can outlive its expired native corpse when
    // the user stays on the deployment screen.
    std::function<void(SoldierPreview&)> localSoldierExpired;
    // Install before item construction. Clear these public hooks before
    // destroying external owners, then clear their retained AI components;
    // held/dropped inventories read the current hooks at actual disposal.
    // True means an actual AI
    // IWeapon/fire listener was installed and needs synchronous realization.
    std::function<bool(HandWeaponState&)> soldierItemCreated;
    std::function<void(HandWeaponState&)> soldierItemRemoving;
    // Attached: actual Kit root/items/pools exist, before enable/selection.
    // Detached: held Kit identity is gone; retained items remain alive.
    std::function<void(SoldierPlayerOwner&,bool attached)> soldierKitChanged;
    std::vector<SoldierPreview*> retainedSoldiers() const;
    std::function<void(uint64_t,M4)> obstacleSound;
    std::function<void()> enginesUpdated;
    std::function<void()> projectileEnginesUpdated;
    std::function<void()> sceneryUpdated;
    // Normal-frequency object effects advance after Armor selection and
    // before the original physics phase, independently of render frequency.
    std::function<void(SoldierPreview&,double)> updateMapCollectibles;
    std::function<void(float)> effectsUpdated;
    // Emitted ordinary mobile objects join the later physics phase.
    // Parent soldier message 9, shared by input and automatic AI resupply.
    void reloadIndependentHand(SoldierPlayerOwner&);
    void pickupIndependentItem(SoldierPlayerOwner&,float reach=0); // 0: as far as the original reaches
    std::function<void(float)> effectsIntegrated;
    // Bind the actual ordinary emitted-object owner, before effects update.
    // Replacing a scene unregisters its detached bodies safely.
    void configureParticleObjects(ParticleScene&);
    const std::string& status() const{return message;}
private:
    std::unique_ptr<ObjectIdentityRegistry> ownedObjectIdentities;
    ObjectIdentityRegistry* objectIdentities=nullptr;
    std::map<ObjectNode*,ObjectIdentityEntry> vehicleIdentities;
    std::map<uint32_t,HostedSonar> vehicleSonars;
    std::set<uint32_t> activeVehicleSonars;
    void updateVehicleSonars(float);
    std::map<std::pair<size_t,size_t>,int> reservedVehicleStations;
    std::set<size_t> guidedVehicleModels;
    void bindVehicleIdentities(ObjectIdentityRegistry*);
    void registerLocalSoldierIdentity(SoldierPreview&);
    void unregisterOwnedObjectIdentity(ObjectNode&);
    void registerVehicleIdentities(size_t);
    void unregisterVehicleIdentities(size_t);
    bool launchGuidedVehicle(size_t firingModel,size_t firingNode,SoldierPlayerOwner&,const VehicleModel&,const VehicleWeaponShot&,double worldTime);
    void enterLocalVehicle(size_t,size_t,bool fake);
    void exitGuidedControl(SoldierPlayerOwner&,bool fake);
    bool returnGuidedControl(SoldierPlayerOwner&);
    void guidedVehicleDestroyed(size_t,size_t);
    void prepareGuidedDamage(size_t,size_t,float);
    void killGuidedPlayer(SoldierPlayerOwner&);
    void dispatchLocalVehicleControl(size_t,size_t,int);
    bool reservedVehicleStation(const VehicleCollisionGraph&,size_t) const;
    void destroyOnVehicleExit(size_t,size_t);
    struct Weapons;
    struct WeaponsDeleter {void operator()(Weapons*) const;};
    std::unique_ptr<Weapons,WeaponsDeleter> weapons;
    void filterSoldierSelectionInput(JeepLiveInput&);
    ArtillerySelection artillerySelection_;
    uint64_t activeScoutCamera=0;
    ArtillerySelection::Context artilleryContext() const;
    void filterArtilleryInput(JeepLiveInput&);
    void toggleScoutCamera(const ScoutCamera*);
    void removeScoutCamera(uint64_t);
    void setCameraTrace(size_t model,size_t owner,uint64_t projectile);
    std::optional<V3> tracedProjectilePosition(uint64_t) const;
    void registerVehicleWeapons(size_t model);
    void removeVehicleWeapons(size_t model);
    void weaponInput(const JeepLiveInput&);
    void weaponUpdate();
    void weaponUpdateLocalPlayer();
    void weaponUpdateWorld();
    void prepareIndependentWeaponInput(SoldierPlayerOwner&,SoldierPreviewInput&,double gameTime);
    void updateIndependentWeaponNormal(SoldierPlayerOwner&);
    void fireIndependentHand(SoldierPlayerOwner&,bool pressed,std::optional<uint32_t> actionIndex);
    void dropIndependentPlayerKit(SoldierPlayerOwner&);
    void updateStaticSupplies(const std::function<void(size_t,size_t)>& updateWeapon={});
    std::vector<SupplyTarget> vehicleSupplyTargets(ObjectNode&,float radius);
    int vehicleRootTeam(const VehicleDynamics&) const;
    DamageAttribution collisionAttacker(const CollisionDamage&,int victimTeam) const;
    double collisionWorldTime()const{return hostedCollisionTime?hostedCollisionTime():double(ticks)/30;}
    JeepLiveWorld* hostedCollisionWorld=nullptr;
    std::map<const VehicleDynamics*,double> localDriverExitTime;
    std::vector<SupplyWeapon> soldierSupplyWeapons();
    std::vector<int> vehicleSupplyWeaponTypes(size_t model,size_t owner) const;
    std::vector<std::function<void()>> pendingObjectRemoval;
    RepairResult useOwnedRepairPack(SoldierPreview&,const SoldierRepairParameters&,const RespawnPlayer&,const SoldierInventory*);
    void configureRepairUser(RepairUser&,const SoldierInventory*);
    void describeRepairProjectile(RepairTarget&,ObjectNode&);
    void prepareWornEquipment(SoldierInventory&,SoldierPreview&,SoldierPreviewInput&);
    void prepareSoldierWeaponInput(SoldierPreviewInput&,bool fire,bool alternateFire);
    void projectileIntegrate();
    void projectileGatherPoints();
    void projectileGatherBodies();
    void projectileSolvePoints();
    void projectileSolveBodies();
    void projectileFinish();
    std::weak_ptr<EmittedObjectWorld> emittedObjects;
    std::vector<VehicleDynamics*> dynamicResponseBodies() const;
    const VehicleModels& vehicleCatalog;
    std::vector<std::pair<size_t,const VehicleModels::ImportedHull*>> eagleDamageEmitters;
    std::vector<std::unique_ptr<VehicleModel>> createdVehicleModels;
    std::function<void(size_t,VehicleDynamics&,float)> rootStepExtension;
    void bindRootStepExtension(size_t);
    size_t addVehicle(const VehicleModel&);
    size_t addSpawnedVehicle(std::unique_ptr<VehicleModel>);
    bool placeItemVehicle(const VehicleWeaponShot&,SoldierPreview&,uint64_t itemOwner);
    bool placementObstructed(const VehicleWeaponDefinition&,SoldierPreview&);
    bool pickUpItemVehicle(SoldierPlayerOwner&);
    void releaseStowedItemVehicle(uint64_t itemOwner);
    std::optional<ObjectSpawnerObject> lookupClaimedKit(size_t model) const;
    float itemPickupRadius(const SoldierInventory&);
    std::map<std::pair<std::string,std::string>,std::optional<ModItemPlacement>> itemPlacements;
    std::map<uint64_t,size_t> stowedItemVehicles;
    GridSegmentSortState placementQuerySort;
    struct LiveSpawner {
        std::shared_ptr<const VehicleSpawnerPlacement> placement;
        ObjectSpawnerState state;
        std::optional<size_t> parent;
        ObjectNode* externalObject=nullptr;
        std::optional<uint64_t> externalOwner;
        bool retired=false;
        LiveSpawner(std::shared_ptr<const VehicleSpawnerPlacement> p,int count,int capacity):
            placement(std::move(p)),state(placement->definition,count,capacity){}
    };
    std::vector<std::unique_ptr<LiveSpawner>> vehicleSpawners;
    std::map<size_t,size_t> initialVehicleSpawners;
    struct UnusedVehicle {const LiveSpawner* spawner;float remaining;};
    std::map<size_t,UnusedVehicle> unusedVehicles; // PCO's own spawner ID and +0x19c.
    void updateUnusedVehicle(size_t model,float elapsed);
    int spawnerPlayers=1,spawnerCapacity=16;
    size_t vehicleSpawnCount=0;
    M4 vehicleSpawnerWorld(const LiveSpawner&) const;
    void updateVehicleSpawners(float);
    std::optional<size_t> createSpawnerVehicle(LiveSpawner&,const std::string&,int);
    bool livingFootPlayerWithin(V3 position,float squaredRadius,bool includeBots) const;
    void retireSpawnerVehicle(size_t);
    void queueVehicleSpawnPointRemoval(size_t vehicle,size_t ancestor);
    void registerProjectileSpawners(uint64_t,const VehicleModel&,VehicleCollisionGraph&);
    void removeProjectileSpawners(uint64_t);
    void registerVehicleSupplies(size_t);
    AnimationRandom supplyRandom;
    const ContactMaterials& contactMaterials;
    const Terrain& terrain;
    SceneAnimation* sceneAnimation=nullptr;
    const CameraShakeDefinitions* cameraShakes=nullptr;
    SoldierPreview* currentSoldier=nullptr;
    std::shared_ptr<int> damageFeedbackLifetime_=std::make_shared<int>(0);
    std::vector<std::unique_ptr<SoldierPreview>> retainedSoldiers_;
    std::vector<SoldierPreview*> allSoldiers() const;
    std::vector<SoldierPreview*> ordinarySoldiers() const;
    struct IndependentPlayer {
        PlayerActionBuffer actions;
        CombatAreaState combat;
        bool automaticSpawns=false;
    };
    std::map<int,IndependentPlayer> independentPlayers;
    bool sharedSoldierGridUpdates=false;
    static void validateMovementAction(const PlayerAction&,bool allowItemMessages=false);
    static void validateIndependentEquipment(const SoldierPlayerOwner&,bool allowReload=false);
    bool beginIndependentPlayerNormal(SoldierPlayerOwner&,const AiPlayerInput&,double gameTime);
    AiServerPlacedSpawnWorld* hostedPlacements=nullptr;
    void clearOccupiedSeat();
    size_t winchModelsScanned=0;
    std::vector<VehicleWinch> winches_;
    std::vector<WinchCargo> cargoHooks;
    void updateWinches(const JeepLiveInput&);
    void updateLocalVehicleInputs(SoldierPreview&,const JeepLiveInput&);
    void sampleLocalVehicleCameras(VehicleDynamics&,size_t owner,const JeepLiveInput&,bool aircraftControl,bool togglesMouseLook);
    void stepPlayers(SoldierPreview&,const JeepLiveInput&);
    void killedIndependentPlayer(int);
    std::optional<IndependentPlayerSpawnProviders> independentSpawnProviders;
    void preflightIndependentSpawns() const;
    bool attemptIndependentSpawn(RespawnPlayer&);
    void validateIndependentSpawnKit(const std::string&) const;

    SoldierPreview* findSoldier(uint64_t objectIdentity) const;
    void retireSoldierObject(uint64_t objectIdentity);
    SoldierSpawnCatalog spawns;
    std::unique_ptr<ConquestState> conquest;
    std::vector<std::unique_ptr<ConquestFlagObject>> conquestObjects;
    std::map<int,ConquestSpawnerBinding> conquestSpawners;
    std::optional<float> pregameRemaining;
    double conquestWorldTime=0;
    bool conquestNetworkMode=false,conquestWorldCleared=false;
    float endRoundRemaining=10;
    bool endRoundRotationDue=false;
    void clearConquestWorld(SoldierPreview&);
    std::vector<ConquestPlayer> conquestPlayers(SoldierPreview&);
    void applyConquestControl(const std::vector<ConquestControlEvent>&);
    CombatAreaSettings combatSettings;
    CombatAreaState combatArea;
    void updatePlayerCombatArea(RespawnPlayer&,SoldierPreview&,CombatAreaState&);
    RespawnClock respawnClock;
    SoldierPlayerOwners playerOwners_;
    RespawnPlayer& player;
    SoldierDeathCamera deathCamera;
    ObjectNode deathCameraObject;
    struct StaticSupply {
        ObjectNode object;
        SupplyDepotState state;
        StaticSupply(const SupplyDepotPlacement& p,float phase):state(p.definition,phase){object.flags=ObjectNode::rootFlag;object.world=p.world;}
    };
    std::vector<SupplyDepotPlacement> supplyPlacements;
    std::vector<std::unique_ptr<StaticSupply>> staticSupplies;
    struct AttachedSupply {
        size_t model,node;
        SupplyDepotState state;
        AttachedSupply(size_t m,size_t n,const SupplyDepotDefinition& d,float phase):model(m),node(n),state(d,phase){}
    };
    std::vector<AttachedSupply> attachedSupplies;
    bool suppliesConfigured=false;
    bool lifecycle=false;
    bool automaticTeamChosen=false;
    uint64_t nextTeamSpawnTick=0;
    size_t respawnCount=0;
    uint32_t spawnRandom=1;
    SpawnPointInputs spawnInputs(const SoldierSpawnPoint&) const;
    void updatePlayer(SoldierPreview&,bool pollRespawns=true);
    void updateRespawns(SoldierPreview&);
    void killed(SoldierPreview&);
    void destroySoldierObject(SoldierPreview&);
    void detachSoldierObject(SoldierPreview&);
    const DamageMaterials* damageMaterials;
    ExplosionDamageQueue blastQueue;
    size_t explosions=0,blastDeliveries=0;
    VehicleStaticContacts scenery;
    std::vector<std::unique_ptr<PassiveVehiclePhysics>> passive;
    PassiveVehiclePhysics::PropellerFactory propellerFactory;
    std::vector<VehicleDynamics*> bodies;
    VehicleSpawnerHolds spawnerHolds;
    SoldierVehicleContacts collisions;
    SimulationCadence cadence{30,0,0,0};
    double elapsed=0;
    bool previousUse=false,waitUseRelease=false,lowAltitude=false;
    std::optional<size_t> exitGestureModel;
    uint64_t exitGestureStart=0;
    float pilotClearance(PassiveVehiclePhysics&);
    bool pilotAirborne(PassiveVehiclePhysics&,float clearance);
    void handleVehicleUse(SoldierPreview&,const JeepLiveInput&,double time);
    float lastUse=-1;
    uint32_t ticks=0;
    std::optional<size_t> driver,pilot,mounted;
    uint32_t gearNoticeStart=0;
    const char* gearNotice=nullptr;
    size_t jeepPosition=0,planePosition=0,mountPosition=0;
    Jeep::Position& occupiedPosition() const;
    VehicleDynamics& occupiedDynamics() const;
    const VehicleExit& occupiedExit() const;
    VehicleSeatCamera& occupiedCamera() const;
    bool vehicleFovSet=false;
    void selectSeat(SoldierPreview&,int number);
    void forcedExit(SoldierPreview&,bool remember);
    std::string message;
    bool toggle(SoldierPreview&);
    void worldStep(SoldierPreview&);
    void explode(VehicleDynamics&,size_t armorIndex);
    void blast(const ExplosionParameters&,uint32_t material,const ArmorState* excludedArmor,ObjectNode& excludedRoot,DamageAttribution={});
    void deliverBlastDamage();
    const SoldierPlayerOwner* damagePlayer(int id)const;
    float applyFriendlyFire(float amount,int playerId,int targetTeam,float ratio)const;
    const SoldierPlayerOwner* resolveDamagePlayer(ArmorState&,DamageAttribution&)const;
    const SoldierPlayerOwner* damageVictim(const SoldierPreview&)const;
    void creditKill(SoldierPreview&,const RespawnPlayer&,const RespawnPlayer&,const DamageAttribution&);
};
}
