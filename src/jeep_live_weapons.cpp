// SPDX-License-Identifier: GPL-3.0-or-later
#include "jeep_live.hpp"
#include "ce_blast_sprites.hpp"
#include "mod_weapon_lock.hpp"
#include "land_sea_controls.hpp"
#include "emitted_object_world.hpp"
#include "particle_effects.hpp"
#include "ai_server_spawn_selection.hpp"
#include "soldier_inventory_hud.hpp"
#include "vehicle_registered_weapons.hpp"
#include "conquest_object.hpp"
#include "vehicle_projectile_world.hpp"
#include "vehicle_weapon_audio.hpp"
#include "projectile_damage.hpp"
#include "crosshair.hpp"
#include "hand_repair.hpp"
#include "soldier_model.hpp"
#include "soldier_kit_world.hpp"
#include <set>
namespace bf {
struct JeepLiveWorld::Weapons {
    struct Mount {
        size_t model,node;uint64_t owner;
        VehicleWeaponState state;
        VehicleWeaponSoundState sound;
        std::vector<ObjectNode*> collisionDummies;
        void syncDummies(){
            for(size_t i=0;i<collisionDummies.size();++i){
                auto& object=*collisionDummies[i];
                const uint32_t flags=(state.dummyDisabled()[i]?1u:0u)|(state.dummyVisibility()[i]?2u:0u);
                if((object.flags&3u)!=flags)object.updateFlags(flags,3u^flags);
            }
        }
        struct EagleFireState {
            std::optional<std::array<size_t,4>> rig;
            float yaw=0,pitch=0;
            uint64_t nextGun=0,lastBomb=0;
            std::array<uint64_t,2> pending{};
            std::array<unsigned,2> recoil{};
            int player=-1;unsigned shells=0;
            bool otherBarrel=false;
            struct Flash {size_t node;V3 offset;uint64_t end;bool additive;};
            std::vector<Flash> flashes;
        } eagle;
        bool independentInput=false;
        // Fire0xe8080/84 retains the triggering BFPlayer until the common
        // normal-update delay expires. Current input refreshes its context.
        SoldierPlayerOwner* delayedShooter=nullptr;
        std::optional<M4> delayedCamera;
        std::optional<uint32_t> delayedInputIndex;
        size_t delayedStation=0;
        bool removed=false,retired=false;V3 restTranslation={0,0,0};
        Mount(size_t m,size_t n,const VehicleWeaponDefinition& definition,const AnimationRandom& random,ParticleRandom& intervals):
            model(m),node(n),owner((uint64_t(1)<<62)|(uint64_t(m)<<32)|(uint64_t(n)<<16)),
            state(definition,ParticleRandom::initialSeed,&intervals),sound(definition.soundScripts,random){}
    };
    JeepLiveWorld& world;
    const VehicleWeaponCatalog& catalog;
    AnimationRandom random;
    std::function<double()> exactTime;
    ParticleRandom ownedEffectRandom;
    ParticleRandom& effectRandom;
    VehicleProjectileWorld projectiles;
    struct EngineNode {size_t model,node;bool usesAirSetting;};
    std::vector<EngineNode> engineNodes;
    std::map<size_t,ModProjectileProfile> launchedFollowers;
    std::vector<std::unique_ptr<Mount>> mounts;
    std::map<std::pair<size_t,size_t>,Mount*> mountNodes;
    // Root getPcos map order, then collectWeapons registration order.
    std::vector<std::vector<Mount*>> supplyMounts;
    const SoldierInventoryCatalog* inventoryCatalog=nullptr;
    Weapons* hostedKitWorld=nullptr;
    PlayerHandOwnership& hand;
    std::unique_ptr<SoldierInventory>& inventory;
    struct DroppedKit {
        std::unique_ptr<SoldierInventory> inventory;
        std::map<int,uint64_t> weaponOwners;
        ObjectNode* root=nullptr;
        std::map<int,std::unique_ptr<VehicleWeaponSoundState>> sounds;
    };
    // Item identity survives transfers between players and dropped Kits.
    std::set<const HandWeaponState*> aiFireItems;
    std::map<uint64_t,DroppedKit> droppedKits;
    GridSegmentSortState placedKitSort;
    // A placed Kit still occupies its ObjectSpawner slot while held or dropped.
    std::map<size_t,ObjectNode*> claimedMapKits;
    std::map<int,uint64_t>& handWeaponOwners;
    uint64_t nextHandIdentity=uint64_t(1)<<59;
    uint64_t& kitOwner;
    ObjectNode*& kitRoot;
    int soldierItemContainerType=-1;
    WeaponSelection& selection;
    std::vector<std::string>& weaponIcons;
    SoldierHealingParameters healing;
    SoldierRepairParameters repair;
    WeaponZoomView& zoomView;
    HandWeaponRecoil& recoil;
    std::map<int,std::unique_ptr<VehicleWeaponSoundState>>& handSounds;
    std::optional<M4>& handWorld;
    std::string& presentedItem;
    int& presentedSlot;
    bool& handWasActive;
    const uint64_t handOwner;
    size_t shots=0,impacts=0;
    std::vector<ce::BlastSprites> eagleBlasts;
    std::vector<ce::RocketSmoke> eagleSmoke;
    struct EagleMuzzleFlare {size_t model,node;V3 offset;uint64_t expires;};
    std::vector<EagleMuzzleFlare> eagleMuzzleFlares;
    struct EagleBurn {
        SoldierPreview* soldier;
        std::optional<uint32_t> life;
        uint64_t expires,next;
        DamageAttribution source;
    };
    std::map<int,EagleBurn> eagleBurns;
#include "jeep_live_mod_lock.inc"
    std::optional<float> modHullHit(const std::optional<VehicleProjectileWorld::ProjectileObject>& shot,VehicleDynamics* target){
        if(!shot||shot->modImpactProfile.empty()||!target||!projectiles.modDirectHitFraction)return {};
        const auto* hull=target->armorFor(0);
        if(!hull||!hull->parameters.enabled||hull->destroyed)return {};
        const auto fraction=projectiles.modDirectHitFraction(shot->modImpactProfile,target->graph.model.nodes.front());
        if(!fraction)return {};
        return hull->maxHitpoints * *fraction;
    }
    void presentEagleBlast(uint64_t owner,const VehicleProjectileWorld::ProjectileObject& shot,const PointProjectileHit& hit){
        auto* listener=world.localPlayerOwner().soldier();
        if(!listener||!shot.firingWeapon||(!hit.target&&hit.targetMaterial==1))return;
        const auto delta=world.playerCamera(*listener).columns[3].xyz-hit.point;
        const float distance=simd_length(delta);
        if(distance>250.f)return;
        const uint64_t now=world.ticks*91ull/75;
        eagleBlasts.erase(std::remove_if(eagleBlasts.begin(),eagleBlasts.end(),[&](const auto& blast){
            return now-blast.start>=blast.duration();
        }),eagleBlasts.end());
        eagleBlasts.push_back({now,hit.point,hit.point+(distance>0?delta*(4.f/distance):V3{0,0,0})});
        if(world.weaponSound&&!shot.firingWeapon->soundScripts.empty()){
            GameplaySoundEvent sound;
            sound.owner=owner;sound.performance=shot.firingWeapon->soundScripts.front();sound.patches={1};
            sound.position=hit.point;sound.pose=matrix_identity_float4x4;sound.pose->columns[3].xyz=hit.point;
            world.weaponSound(sound);
        }
    }
    Weapons(JeepLiveWorld& w,const VehicleWeaponCatalog& c,const AnimationRandom& r,const std::function<double()>& time,ParticleRandom* effectsRandom,ObjectIdentityRegistry* identities):
        world(w),catalog(c),random(r),exactTime(time),effectRandom(effectsRandom?*effectsRandom:ownedEffectRandom),
        projectiles(c,w.terrain,w.contactMaterials,&effectRandom,identities),
        hand(w.playerOwners_.find(w.player.id)->hand),inventory(hand.inventory),handWeaponOwners(hand.weaponOwners),
        kitOwner(hand.kitOwner),kitRoot(hand.kitRoot),
        selection(hand.selection),weaponIcons(hand.weaponIcons),zoomView(hand.zoom),recoil(hand.recoil),handSounds(hand.sounds),
        handWorld(hand.world),presentedItem(hand.presentedItem),presentedSlot(hand.presentedSlot),handWasActive(hand.wasActive),handOwner(hand.presentationOwner) {
        demand(bool(random)&&bool(exactTime),"Missing shared weapon random/exact-time provider");
        projectiles.configureWorld(&w.scenery,&w.collisions);
        projectiles.childSpawnersCreated=[this](uint64_t owner,const VehicleModel& model,VehicleCollisionGraph& graph){
            world.registerProjectileSpawners(owner,model,graph);
        };
        projectiles.childSpawnersRemoved=[this](uint64_t owner){world.removeProjectileSpawners(owner);};
        projectiles.scoutPlaced=[this](const ScoutCamera& camera){
            if(camera.player==world.player.id&&world.scoutCameraPlaced)world.scoutCameraPlaced();
        };
        projectiles.scoutRemoved=[this](uint64_t id){world.removeScoutCamera(id);};
        projectiles.eagleHandEmitter=[this](const auto& shot,uint64_t tick,V3 pos,V3 vector){
            using Round=VehicleProjectileDefinition::EagleHandRound;
            if(shot.definition->eagleHand==Round::Flame){
                eagleSmoke.push_back({tick,tick,pos,vector,ce::RocketSmoke::Kind::HandFlame});
                return;
            }
            // 44f350 emits from the moving gas canister after tick 36.
            const auto& basis=shot.object->worldTransform();
            const float nozzle=(5.f+float(random()&1))*.1f;
            const V3 outlet=pos+basis.columns[1].xyz*.3f+vector*nozzle;
            eagleSmoke.push_back({tick,tick,outlet,vector*3.f,ce::RocketSmoke::Kind::Gas});
            if(tick&7)return;
            const auto attribution=shot.damageSource(simulationTime());
            for(const auto& owner:world.playerOwners_.records()){
                auto* victim=owner->soldier();
                if(!victim||victim->dead()||victim->removed()||victim->seated())continue;
                const V3 position=victim->state().object.worldPosition();
                if(simd_distance_squared(position,pos)<100.f)world.damageSoldier(*victim,8.f,position,attribution);
            }
        };
        if(c.eagleRocketSmoke)projectiles.importedRocketSmoke=[this](unsigned tick,V3 pos,V3 speed){
            auto* listener=world.localPlayerOwner().soldier();
            if(!listener||simd_distance_squared(world.playerCamera(*listener).columns[3].xyz,pos)>250.f*250.f)return;
            const auto now=world.ticks*91ull/75+tick;
            eagleSmoke.push_back({now,now,pos,speed*.5f});
        };
        projectiles.importedWeaponVehicle=[this](uint64_t owner)->const VehicleDynamics*{
            const size_t m=(owner&~(uint64_t(1)<<62))>>32,n=(owner>>16)&0xffff;
            auto found=mountNodes.find({m,n});
            if(found==mountNodes.end()||found->second->owner!=owner||found->second->retired)return nullptr;
            return world.bodies[m];
        };
        projectiles.firingTeam=[this](int id){const auto* shooter=world.damagePlayer(id);return shooter?shooter->player.team:0;};
        projectiles.controlledObjectForPlayer=[this](int id){return world.playerControlledObject(id);};
        projectiles.modRunningEngines=[this]{
            std::vector<ModRunningEngine> result;
            for(const auto& engine:engineNodes){
                auto& body=*world.bodies[engine.model];
                if(body.removed()||body.destroyed(0)||!body.engineState(engine.node).running)continue;
                auto& part=body.graph.nodes[engine.node]->object;
                if(part.destroyed||(part.flags&1u))continue;
                auto* root=&body.graph.nodes.front()->object;
                auto id=world.vehicleIdentities.find(root);
                if(id!=world.vehicleIdentities.end())
                    result.push_back({&part,engine.usesAirSetting,id->second.id,world.vehicleRootTeam(body),
                        mountedStation(body)==ModWeaponStation::Aircraft&&!world.isGuidedVehicle(engine.model)});
            }
            return result;
        };
        projectiles.bindModLaunch=[this](auto& profile,int player,const auto& shot){bindModShot(profile,player,shot);};
        projectiles.event=[this](const VehicleWeaponEvent& e){emit(e);};
        projectiles.soundEvent=[this](const GameplaySoundEvent& e){if(world.weaponSound)world.weaponSound(e);};
        projectiles.detonation=[this](uint64_t owner,const VehicleProjectileDefinition& definition,ObjectNode& source){
            using Round=VehicleProjectileDefinition::EagleHandRound;
            if(definition.eagleBlastDamage&&(definition.eagleHand==Round::Grenade||definition.eagleHand==Round::Charge)){
                const auto shot=projectiles.projectileForRoot(source);
                if(shot){
                    PointProjectileHit location;location.point=source.worldPosition();
                    if(catalog.eagleBlastPresentation)presentEagleBlast(owner,*shot,location);
                    EagleWeaponMount blast{};blast.kind=EagleMountKind::TankGun;blast.damage=definition.eagleBlastDamage;
                    // 435c80 selects 180 native units for Grenade2 and Bomb.
                    // The placed ExpPack2 uses the ordinary 120-unit radius.
                    eagleImpact(blast,source,location,nullptr,nullptr,shot->damageSource(simulationTime()),
                        definition.eagleHand==Round::Grenade?18.f:12.f);
                }
                return;
            }
            // Unattached Projectile::startEndEffect: authored playEffect uses
            // an upward Y axis, then secondary-material blast at exact position.
            VehicleWeaponEvent e;e.kind=VehicleWeaponEvent::Kind::EndEffect;e.owner=owner;
            e.effect=definition.endEffect;e.world.columns[3].xyz=source.worldPosition();
            if(definition.useMMOnEndEffect)if(auto material=projectiles.endEffectMaterial(owner)){
                e.attackerMaterial=uint32_t(definition.secondaryMaterial);e.targetMaterial=uint32_t(*material);e.effectSelectionAngle=1;
            }
            emit(e);
            if(world.damageMaterials){auto plan=originalUnattachedProjectileEndEffect(definition,*world.damageMaterials,source.worldPosition());
                if(plan.blast){
                    ++world.explosions;
                    auto shot=projectiles.projectileForRoot(source);
                    auto attribution=shot?shot->damageSource(simulationTime()):DamageAttribution{};
                    auto* target=shot?shot->proximityTarget:nullptr;
                    ArmorState* excluded=nullptr;
                    if(auto damage=modHullHit(shot,target)){
                        excluded=target->armorFor(0);
                        world.damageVehicle(*target,0,*damage,source.worldPosition(),attribution);
                    }
                    world.blast(*plan.blast,plan.blastMaterial,excluded,source,attribution);
                }}
        };
        projectiles.impact=[this](uint64_t owner,const VehicleProjectileDefinition& definition,V3 launch,ObjectNode& source,
            const PointProjectileHit& hit,VehicleDynamics* target,size_t targetNode,bool objectHit){
            ++impacts;if(!world.damageMaterials)return;
            ArmorState* armor=target?target->armorFor(targetNode):nullptr;
            auto* soldier=world.findSoldier(hit.target);
            bool soldierHit=soldier&&!soldier->removed();
            if(definition.eagleHand==VehicleProjectileDefinition::EagleHandRound::Flame){
                auto shot=projectiles.projectileForRoot(source);
                EagleWeaponMount profile{};profile.kind=EagleMountKind::Flame;
                eagleImpact(profile,source,hit,soldier,target,shot?shot->damageSource(simulationTime()):DamageAttribution{});
                return;
            }
            if(definition.eagleHand==VehicleProjectileDefinition::EagleHandRound::Gas)return;
            if(definition.eagleWeapon){
                auto shot=projectiles.projectileForRoot(source);
                if(definition.eagleWeapon->explosive()&&catalog.eagleBlastPresentation&&shot)presentEagleBlast(owner,*shot,hit);
                eagleImpact(*definition.eagleWeapon,source,hit,soldier,target,shot?shot->damageSource(simulationTime()):DamageAttribution{});
                return;
            }
            ProjectileImpactInputs input;
            input.projectileRootPosition=source.worldPosition();input.relativePoint=hit.relativePoint();
            input.launchPosition=launch;input.velocity=hit.relativeVelocity;input.normal=hit.normal;
            input.attackerMaterial=hit.sourceMaterial;input.targetMaterial=hit.targetMaterial;
            input.objectHit=objectHit;input.targetArmor=soldierHit&&soldier->healthEnabled()?soldier->obstacleArmor():armor;
            input.sameRoot=target?&source.root()==&target->graph.nodes[targetNode]->object.root():
                soldierHit&&&source.root()==&soldier->state().object.root();
            auto plan=originalProjectileImpact(definition,*world.damageMaterials,input);
            if(plan.collisionEffect){VehicleWeaponEvent e;e.kind=VehicleWeaponEvent::Kind::Impact;e.owner=owner;
                e.world=collisionEffectTransform(plan.point,plan.normal);e.velocity=hit.relativeVelocity;
                e.attackerMaterial=input.attackerMaterial;e.targetMaterial=input.targetMaterial;
                e.angle=plan.absoluteCosine;e.speed=plan.speed;e.effectSelectionAngle=plan.effectSelectionAngle;emit(e);}
            const auto shot=projectiles.projectileForRoot(source);
            const auto attribution=shot?shot->damageSource(simulationTime()):DamageAttribution{};
            if(objectHit&&!input.sameRoot&&definition.eagleBulletDamage){
                if(soldierHit){
                    plan.giveDirectDamage=true;
                    plan.directDamage=*definition.eagleBulletDamage;
                }else if(target&&target->armorFor(0)){
                    auto hull=world.vehicleCatalog.importedHulls.find(canonical(target->graph.model.name));
                    if(hull!=world.vehicleCatalog.importedHulls.end()){
                        targetNode=0;armor=target->armorFor(0);
                        plan.directDamage=hull->second.hit(0,*definition.eagleBulletDamage,armor->hitpoints);
                        plan.giveDirectDamage=plan.directDamage>0;
                    }
                }
            }
            // A local mod can route a direct part contact to the parent hull's
            // health pool. Keep the normal effects, attribution and nearby blast.
            if(objectHit&&!input.sameRoot&&!soldierHit)if(auto damage=modHullHit(shot,target)){
                targetNode=0;armor=target->armorFor(0);
                plan.directDamage=*damage;plan.giveDirectDamage=true;plan.blastExcludedArmor=armor;
            }
            if(plan.giveDirectDamage){
                if(soldierHit){
                    world.hitHead=hit.targetMaterial==40; // "Soldier Head" in the games' own table of materials
                    world.damageSoldier(*soldier,plan.directDamage,plan.damageOrigin,attribution);world.hitHead=false;
                }
                else if(armor)world.damageVehicle(*target,targetNode,plan.directDamage,plan.damageOrigin,attribution);
            }
            if(plan.blast){
                ++world.explosions;
                world.blast(*plan.blast,plan.blastMaterial,plan.blastExcludedArmor,source,attribution);
            }
            if(shot&&world.aiProjectileImpact&&plan.collisionEffect){
                auto* object=soldierHit?&soldier->state().object:target?&target->graph.nodes.at(targetNode)->object:nullptr;
                world.aiProjectileImpact(*shot,object,plan,objectHit);
            }
        };
        for(size_t model=0;model<w.bodies.size();++model)registerVehicle(model);
    }
    void createPlayerKit(SoldierPlayerOwner& owner,const std::string& name,const std::function<uint32_t()>& resetAnimationDefaults={},std::optional<double> pickupTime={},const SoldierPack* pack=nullptr) {
        demand(inventoryCatalog,"Soldier inventory catalog is not configured");
        demand(bool(world.soldierItemCreated)==bool(world.soldierItemRemoving),"Incomplete actual soldier item lifecycle hooks");
        const bool observed=bool(world.soldierItemCreated)||bool(world.soldierKitChanged);
        auto& state=owner.hand;
        demand(!state.kitRoot&&(!state.inventory||!state.inventory->kit()),"New player kit would overwrite an owned Kit");
        state.inventory=std::make_unique<SoldierInventory>(*inventoryCatalog,catalog,world.bundleVariantOrdinal,&effectRandom);
        state.inventory->observeSelection([stable=&state](int index){stable->selection.selectItem(index);});
        state.kitOwner=nextHandIdentity++;
        if(world.soldierItemCreated){
            // FireArms constructs its projectile pool before SimpleObject's
            // IWeapon init. The consumer may initialize a separate projectile.
            state.inventory->observeItems([this,stable=&state](HandWeaponState& item){
                const auto identity=nextHandIdentity++;stable->weaponOwners[item.definition().itemIndex]=identity;
                if(!item.firearms().definition().projectile.empty())projectiles.prepareWeaponPool(identity,item.firearms().definition());
                if(world.soldierItemCreated&&world.soldierItemCreated(item))aiFireItems.insert(&item);
            },[this](HandWeaponState& item){
                // Public-hook removal is the lifetime boundary for external
                // owners, including observers inside retained dropped Kits.
                if(world.soldierItemRemoving)world.soldierItemRemoving(item);
                aiFireItems.erase(&item);
            });
        }
        state.inventory->constructKitItems(name,pack);
        const auto& kit=*state.inventory->kit();demand(bool(kit.worldGeometry),"Kit lacks authored world geometry");
        const auto& geometry=*kit.worldGeometry;
        state.kitRoot=&world.scenery.addMeshRoot(state.kitOwner,geometry.mesh,geometry.geometry,geometry.scale,
            0x02090c43u|(geometry.collisionPhysics?0x200u:0u),kitTemplateClass);
        if(auto* soldier=owner.soldier()){
            state.inventory->constructItemObjectPoses(*state.kitRoot);
            state.inventory->bindItemObjectOwner(soldier->state().object);
        }
        state.weaponIcons=kit.weaponIcons;state.selection.setCount(int(state.weaponIcons.size()));
        if(pack){ // one picture for each thing, in the order of their keys
            state.weaponIcons.clear();std::vector<int> shown;
            for(int slot=1;slot<=8;++slot)for(const auto& item:pack->items)
                if(item.slot==slot&&state.inventory->items().count(slot)){state.weaponIcons.push_back(item.icon);shown.push_back(slot);}
            state.selection.setCount(int(shown.size()));state.selection.items=std::move(shown);
        }
        for(const auto& [slot,item]:state.inventory->items()){
            item->bindZoom(&state.zoom);
            state.sounds[slot]=std::make_unique<VehicleWeaponSoundState>(item->firearms().definition().soundScripts,random);
        }
        for(const auto& [slot,item]:state.inventory->items()){
            if(state.weaponOwners.count(slot))continue;
            const uint64_t weaponOwner=nextHandIdentity++;state.weaponOwners[slot]=weaponOwner;
            if(!item->firearms().definition().projectile.empty())projectiles.prepareWeaponPool(weaponOwner,item->firearms().definition());
        }
        // pickupKit0xdc47c..534: actual Kit identity and children precede root
        // AI update and one-time KitTemplate initialization, then selection.
        owner.rememberPickedUpKit(kit.name,world.spawns.kits);
        state.inventory->pickupRetained(pickupTime.value_or(double(world.ticks)/30),0,resetAnimationDefaults,[&]{
            if(observed&&world.soldierKitChanged)world.soldierKitChanged(owner,true);
        });
    }
    std::map<const VehicleCollisionGraph*,size_t> modelIndices;
    void registerVehicle(size_t model) {
        demand(model==supplyMounts.size()&&model<world.bodies.size(),"Vehicle weapons require a new appended object identity");
        auto& graph=world.bodies[model]->graph;
        demand(model<(uint64_t(1)<<30)&&graph.model.nodes.size()<(uint64_t(1)<<16),"Vehicle weapon owner identity exhausted");
        modelIndices.emplace(&graph,model);
        for(size_t node=0;node<graph.model.nodes.size();++node){
            const auto& part=graph.model.nodes[node];if(part.type!="engine")continue;
            const auto type=canonical(part.properties.at("setenginetype"));
            // BFV EngineTemplate registration 0x612eb3..613050 and the
            // Projectile update's enum mask. Rocket engines share the air
            // setting and torpedo engines share the ground/water setting.
            engineNodes.push_back({model,node,type=="c_etplane"||type=="c_etrocket"||type=="c_ethelicopter"});
        }
        supplyMounts.emplace_back();
        for(size_t node=0;node<graph.model.nodes.size();++node)
            if(auto definition=catalog.weapons.find(graph.model.nodes[node].name);definition!=catalog.weapons.end()){
                auto mount=std::make_unique<Mount>(model,node,definition->second,random,effectRandom);
                mount->restTranslation=graph.nodes[node]->object.relativeTransform().columns[3].xyz;
                if(!definition->second.eagleMount&&!definition->second.visibleDummyModel.nodes.empty()){
                    for(size_t child=node+1;child<graph.model.nodes.size()&&graph.modelIndex.contains(node,child);++child){
                        const auto& source=graph.model.nodes[child];
                        if(source.parent==int(node)&&source.authoredChildIndex<0&&source.name==definition->second.visibleDummy)
                            mount->collisionDummies.push_back(&graph.nodes[child]->object);
                    }
                    const auto& dummy=definition->second.visibleDummyModel.nodes.front();
                    if(dummy.properties.count("hascollisionphysics")&&dummy.scalar("hascollisionphysics")==1)
                        demand(mount->collisionDummies.size()==mount->state.dummyVisibility().size(),"Mounted firearm missing its collision dummy children");
                    mount->syncDummies();
                }
                // FireArms::initProjectilePool0xe589c is per newly constructed
                // weapon. Non-networked projectiles allocate no pool.
                if(!definition->second.guidedControlTarget)projectiles.prepareWeaponPool(mount->owner,definition->second);
                demand(mountNodes.emplace(std::make_pair(model,node),mount.get()).second,"Duplicate live vehicle weapon node");
                if(auto owner=graph.modelIndex.controlOwner(node))
                    stationGuns[&graph.nodes[*owner]->object].push_back(mount.get());
                mounts.push_back(std::move(mount));
            }
        auto positions=vehicleControlObjectIds(graph);std::sort(positions.begin(),positions.end());
        for(const auto& position:positions){
            forEachMountedWeapon(graph,position.second,[&](size_t node,const std::string& type){
                if(type=="firearmsbundle")return;
                const auto found=mountNodes.find({model,node});
                if(found!=mountNodes.end())supplyMounts[model].push_back(found->second);
            });
        }
    }
    void removeVehicle(size_t model) {
        demand(model<supplyMounts.size(),"Removing an unregistered vehicle weapon owner");
        for(const auto& node:world.bodies[model]->graph.nodes)stationGuns.erase(&node->object);
        for(auto& item:mounts)if(item->model==model&&!item->retired){
            auto& mount=*item;const auto pose=world.modelWorld(model,mount.node);
            sounds(mount.sound.stop(mount.owner,pose));
            // FireArms destruction0xe5bdc..e5cc8 releases this owner's slots;
            // the projectile manager defers their actual deletion safely.
            projectiles.releaseWeaponPool(mount.owner);
            const auto& definition=mount.state.definition();
            auto stop=[&](uint64_t owner){VehicleWeaponEvent event;event.kind=VehicleWeaponEvent::Kind::MuzzleStop;event.owner=owner;emit(event);};
            for(size_t n=0;n<definition.childEffects.size();++n)stop(mount.owner|uint64_t(0x8000+n));
            if(!definition.barrelEffect.empty())for(size_t n=0;n<definition.muzzles.size();++n)stop(mount.owner|uint64_t(n+1));
            mount.removed=true;mount.retired=true;
        }
    }
    ~Weapons(){
        projectiles.clear();
        for(const auto& owner:world.playerOwners_.records())if(owner->hand.kitRoot)
            world.scenery.removeMeshRoot(*owner->hand.kitRoot);
        for(auto& [owner,kit]:droppedKits){(void)owner;if(kit.root)world.scenery.removeMeshRoot(*kit.root);}
        for(const auto& owner:world.playerOwners_.records())if(owner->hand.world)
            for(auto& [slot,sound]:owner->hand.sounds){(void)slot;sounds(sound->stop(owner->hand.presentationOwner,*owner->hand.world));}
        for(const auto& m:mounts)if(!m->removed)sounds(m->sound.stop(m->owner,world.modelWorld(m->model,m->node)));
        for(const auto& owner:world.playerOwners_.records())owner->hand.resetHeldState();
        droppedKits.clear(); // Item hooks run while this world/marker map exist.
    }
    void emit(const VehicleWeaponEvent& e){if(world.weaponEvent)world.weaponEvent(e);}
    void sounds(const std::vector<GameplaySoundEvent>& events){if(world.weaponSound)for(const auto& e:events)world.weaponSound(e);}
    double timer() const{return exactTime();}
    double simulationTime() const{
        // WorldPref increments its uint32 tick BEFORE object/input work and
        // multiplies by a double reciprocal of float FPS (0x4072d0..0x40731c).
        return double(uint32_t(world.ticks+1))*(1.0/double(30.f));
    }
    void reloadSound(Mount& m,uint32_t before,M4 pose){
        if(before==m.state.reloadSerial()||m.state.definition().soundScripts.empty()||!world.weaponSound)return;
        GameplaySoundEvent e;e.owner=m.owner;e.performance=m.state.definition().soundScripts.front();e.patches={1};e.pose=pose;e.position=pose.columns[3].xyz;world.weaponSound(e);
    }
    unsigned refill(Mount& mount,unsigned amount,SoldierPreview* occupant){
        return mount.state.reloadAmmo(amount,[&]{
            const auto before=mount.state.reloadSerial();
            mount.state.reload();
            reloadSound(mount,before,world.modelWorld(mount.model,mount.node));
        },[&]{if(occupant)occupant->triggerRefillAmmoSound();});
    }
    void children(Mount& m,VehicleWeaponEvent::Kind kind){
        auto& body=*world.bodies[m.model];auto pose=world.modelWorld(m.model,m.node);
        const auto& effects=m.state.definition().childEffects;
        for(size_t n=0;n<effects.size();++n){VehicleWeaponEvent e;e.kind=kind;e.owner=m.owner|uint64_t(0x8000+n);e.effect=effects[n].effect;
            e.emitterParent={WeaponEffectParent::Kind::Vehicle,m.model};
            e.world=originalMatrixMultiply(effects[n].relative,pose);e.velocity=rootTangentSpeed(e.world.columns[3].xyz,body.graph.nodes.front()->object.worldPosition(),body.body.linear.velocity,body.body.angular.velocity);emit(e);}
    }
    void stopHandPresentation(bool releaseSounds=true) {
        if(handWorld)for(auto& [slot,sound]:handSounds){(void)slot;sounds(sound->stop(handOwner,*handWorld));}
        if(releaseSounds)handSounds.clear();handWorld.reset();presentedItem.clear();presentedSlot=-1;handWasActive=false;recoil={};
    }
    void removeKitRoot(ObjectNode& root){
        for(auto i=claimedMapKits.begin();i!=claimedMapKits.end();++i)if(i->second==&root){
            world.retireSpawnerVehicle(i->first);claimedMapKits.erase(i);break;
        }
        world.scenery.removeMeshRoot(root);
    }
    void destroyDroppedKit(uint64_t owner) {
        if(!droppedKits.count(owner))return;
        // Kit::handleMessage queues object destruction; its weapon destructors
        // run in ObjectManager's later destroyObjects phase, not this callback.
        projectiles.deferObjectDestruction(owner,[this,owner]{
            auto i=droppedKits.find(owner);if(i==droppedKits.end())return;
            for(const auto& [slot,weapon]:i->second.weaponOwners){(void)slot;world.releaseStowedItemVehicle(weapon);projectiles.releaseWeaponPool(weapon);}
            removeKitRoot(*i->second.root);
            droppedKits.erase(i);
        });
    }
    M4 kitDropWorld(SoldierPreview& soldier,GridSegmentSortState& sort) {return kitDropWorld(soldier.state().object.worldTransform(),sort);}
    M4 kitDropWorld(const M4& from,GridSegmentSortState& sort) {
        KitDropQueries queries;
        queries.terrain=[&](float x,float z){auto sample=world.terrain.facetedCollisionSurfaceAt(x,z);return std::make_pair(sample.height,sample.normal);};
        queries.objects=[&](V3 start,V3 direction){
            GridSegmentResults roots;world.scenery.pointSegmentQuad(start,direction,roots);
            world.collisions.pointSegmentQuad(start,direction,roots);world.scenery.pointSegmentBinary(start,direction,roots);
            world.collisions.pointSegmentBinary(start,direction,roots);
            sortGridSegmentResults(roots,sort);CollisionTraversalContext context;
            return originalKitDropObjectIntersection(start,direction,roots,context,[&](ObjectNode& object){
                // BFSoldier::queryInterface0x81a60c..81a628 also exposes PCO.
                if(world.findSoldier(reinterpret_cast<uintptr_t>(&object)))return true;
                // The live graph's PCO provider is an actual interface owner;
                // a vehicle name or an enclosing hull does not establish it.
                auto resolved=world.collisions.resolve(reinterpret_cast<uintptr_t>(&object));
                return resolved&&resolved->first&&resolved->first->graph.model.nodes[resolved->second].type=="playercontrolobject";
            });
        };
        return originalKitDropPlacement(from,queries);
    }
    void dropKit(SoldierPlayerOwner& player,bool destroy,Weapons& presenter) {
        auto& held=player.hand;
        if(!held.inventory||!held.inventory->kit()){
            if(world.soldierKitChanged&&player.soldier())world.soldierKitChanged(player,false);
            return;
        }
        demand(player.soldier()&&held.kitRoot,"Kit drop requires its soldier and persistent root");
        held.inventory->disable(simulationTime());
        if(player.bot){
            presenter.stopIndependentHand(player);
            held.world.reset();held.presentedItem.clear();held.presentedSlot=-1;held.wasActive=false;held.recoil={};
        }else stopHandPresentation(false);
        retainKit(player,destroy);
    }
    void retainKit(SoldierPlayerOwner& player,bool destroy){
        auto& h=player.hand;
        const auto placement=kitDropWorld(*player.soldier(),h.dropSort);
        const auto owner=h.kitOwner;
        const auto lifetime=h.inventory->kit()->timeToLiveAfterDeath;
        if(h.inventory->hasItemObjectPoses())
            h.inventory->putItemObjectsInKit(*h.kitRoot);
        h.kitRoot->updateFlags(0,1);h.kitRoot->world=placement;h.kitRoot->updateCollisionFlags(ObjectNode::boundsDirty|ObjectNode::gridDirty);
        droppedKits.emplace(owner,DroppedKit{std::move(h.inventory),std::move(h.weaponOwners),h.kitRoot,std::move(h.sounds)});
        h.kitOwner=0;h.kitRoot=nullptr;h.weaponOwners.clear();
        if(world.soldierKitChanged)world.soldierKitChanged(player,false);
        if(destroy)destroyDroppedKit(owner);
        else projectiles.scheduleObjectMessage(owner,lifetime,[this,owner]{destroyDroppedKit(owner);});
    }
    // Battle Royale: the same clothes with other things in them. Not while his hands are busy.
    bool equipPack(SoldierPlayerOwner& player,const SoldierPack& pack,Weapons& presenter){
        auto* soldier=player.soldier();auto& held=player.hand;
        if(!soldier||soldier->seated()||soldier->dead()||!held.inventory||!held.inventory->kit())return false;
        const auto* active=held.inventory->selectedItem();
        if(held.recoil.remaining||(active&&!active->canChange(held.recoil.remaining)))return false;
        const std::string clothes=held.inventory->kit()->name;auto& actor=*soldier;
        dropKit(player,true,presenter);
        const auto lower=[&]{return actor.lowerAnimation()?actor.lowerAnimation()->flags():0u;};
        createPlayerKit(player,clothes,[&]{actor.resetDefaultAnimations();return lower();},simulationTime(),&pack);
        if(player.bot)presenter.presentIndependentHandItem(player);else{presentedItem.clear();presentHandItem(lower());}
        return true;
    }
    uint64_t layThing(const std::string& key,const M4& floor){
        demand(bool(inventoryCatalog),"Things to find need the inventory catalog");
        const auto name=std::string(SoldierInventoryCatalog::looseItem)+key;const auto found=inventoryCatalog->kits.find(canonical(name));
        if(found==inventoryCatalog->kits.end())return 0;
        placeKit(name,originalMatrixMultiply(found->second.rest,floor),true);return droppedKits.rbegin()->first;
    }
    void removeKit(uint64_t owner){
        const auto i=droppedKits.find(owner);if(i==droppedKits.end())return;
        projectiles.cancelObjectMessages(owner);i->second.root->updateFlags(1);destroyDroppedKit(owner);
    }
    void placeKit(const std::string& name,const M4& from,bool exactly){
        demand(inventoryCatalog&&inventoryCatalog->kits.count(canonical(name)),"A placed kit is not in the inventory catalog");
        DroppedKit laid;const auto owner=nextHandIdentity++;
        laid.inventory=std::make_unique<SoldierInventory>(*inventoryCatalog,catalog,world.bundleVariantOrdinal,&effectRandom);
        if(world.soldierItemCreated)laid.inventory->observeItems([this,guns=&laid.weaponOwners](HandWeaponState& item){
            const auto identity=nextHandIdentity++;(*guns)[item.definition().itemIndex]=identity;
            if(!item.firearms().definition().projectile.empty())projectiles.prepareWeaponPool(identity,item.firearms().definition());
            if(world.soldierItemCreated(item))aiFireItems.insert(&item);
        },[this](HandWeaponState& item){
            if(world.soldierItemRemoving)world.soldierItemRemoving(item);
            aiFireItems.erase(&item);
        });
        laid.inventory->constructKitItems(name);
        const auto& kit=*laid.inventory->kit();demand(bool(kit.worldGeometry),"Kit lacks authored world geometry");
        const auto& geometry=*kit.worldGeometry;
        laid.root=&world.scenery.addMeshRoot(owner,geometry.mesh,geometry.geometry,geometry.scale,
            0x02090c43u|(geometry.collisionPhysics?0x200u:0u),kitTemplateClass);
        laid.inventory->constructItemObjectPoses(*laid.root);
        for(const auto& [slot,item]:laid.inventory->items()){
            laid.sounds[slot]=std::make_unique<VehicleWeaponSoundState>(item->firearms().definition().soundScripts,random);
            if(laid.weaponOwners.count(slot))continue;
            const uint64_t gun=nextHandIdentity++;laid.weaponOwners[slot]=gun;
            if(!item->firearms().definition().projectile.empty())projectiles.prepareWeaponPool(gun,item->firearms().definition());
        }
        laid.root->updateFlags(0,1);laid.root->world=exactly?from:kitDropWorld(from,placedKitSort);
        laid.root->updateCollisionFlags(ObjectNode::boundsDirty|ObjectNode::gridDirty);
        droppedKits.emplace(owner,std::move(laid));
    }
    bool pickupKit(SoldierPlayerOwner& player,Weapons& presenter,float reach=0) {
        auto* soldier=player.soldier();
        if(!soldier||soldier->seated()||soldier->dead())return false;
        auto& held=player.hand;
        const auto* active=held.inventory?held.inventory->selectedItem():nullptr;
        if(held.recoil.remaining||(active&&!active->canChange(held.recoil.remaining))||!held.pickupClock.ready(simulationTime()))return false;
        CollisionTraversalContext context;
        auto& actor=*soldier;
        const auto origin=actor.state().object.worldPosition();
        const auto radius=std::max(std::max(reach,world.soldierKitReach),held.inventory?world.itemPickupRadius(*held.inventory):1.100000023841858f);
        auto* found=originalFindKitObject(origin,world.scenery.collisionBinaryRoot(),world.scenery.collisionQuadGrid(),context,radius);
        // Map ObjectSpawners own their unclaimed Kits in the vehicle-object grid.
        // Dropped Kits live in the scenery grid; compare their original root distances.
        float nearest=found?simd_distance_squared(found->worldPosition(),origin):100000.f;
        std::optional<size_t> placed;
        world.collisions.anyRootCandidate({CollisionCandidateRequest::Kind::Sphere,origin,{},radius,ObjectNode::rootFlag|0x400u},[&](VehicleDynamics& candidate){
            auto& node=candidate.graph.nodes.front()->object;
            if(node.templateClass!=kitTemplateClass||candidate.removed()||candidate.inItemInventory)return false;
            const float distance=simd_distance_squared(node.worldPosition(),origin);
            if(distance<nearest){nearest=distance;placed=modelIndices.at(&candidate.graph);}
            return false;
        });
        const auto lower=[&]{return actor.lowerAnimation()?actor.lowerAnimation()->flags():0u;};
        const auto resetAnimations=[&]{actor.resetDefaultAnimations();return lower();};
        if(placed){
            const auto& definition=world.modelDefinition(*placed);
            const auto kit=inventoryCatalog->kits.find(canonical(definition.name));
            if(kit==inventoryCatalog->kits.end()||kit->second.itemType!=soldierItemContainerType)return false;
            dropKit(player,false,presenter);
            createPlayerKit(player,definition.name,resetAnimations,simulationTime());
            auto& unclaimed=*world.bodies[*placed];
            unclaimed.inItemInventory=true;
            unclaimed.graph.nodes.front()->object.updateFlags(1);
            world.collisions.remove(unclaimed.graph);
            claimedMapKits.emplace(*placed,held.kitRoot);
        }else{
            if(!found)return world.pickUpItemVehicle(player);
            auto selected=std::find_if(droppedKits.begin(),droppedKits.end(),[&](const auto& entry){return entry.second.root==found;});
            if(selected==droppedKits.end()||selected->second.inventory->kit()->itemType!=soldierItemContainerType)return false;
            const uint64_t owner=selected->first;
            // Kit::handlePickup cancels expiry before dropKit publishes the former kit.
            projectiles.cancelObjectMessages(owner);dropKit(player,false,presenter);
            auto& retained=selected->second;
            held.inventory=std::move(retained.inventory);held.weaponOwners=std::move(retained.weaponOwners);
            held.kitRoot=retained.root;held.kitOwner=owner;held.sounds=std::move(retained.sounds);droppedKits.erase(selected);
            if(held.inventory->hasItemObjectPoses())held.inventory->bindItemObjectOwner(actor.state().object);
            held.inventory->observeSelection([state=&held](int slot){state->selection.selectItem(slot);});
            held.weaponIcons=held.inventory->kit()->weaponIcons;held.selection.setCount(int(held.weaponIcons.size()));
            for(const auto& [slot,item]:held.inventory->items()){
                item->bindZoom(&held.zoom);
                if(!held.sounds.count(slot))held.sounds[slot]=std::make_unique<VehicleWeaponSoundState>(item->firearms().definition().soundScripts,random);
            }
            player.rememberPickedUpKit(held.inventory->kit()->name,world.spawns.kits);
            held.inventory->pickupRetained(simulationTime(),lower(),resetAnimations,[&]{
                if(world.soldierKitChanged)world.soldierKitChanged(player,true);
            });
        }
        held.pickupClock.pickedUp(simulationTime());
        if(player.bot)presenter.presentIndependentHandItem(player);else presentHandItem(lower());
        return true;
    }
    void presentHandItem(uint32_t lower) {
        if(!inventory||!world.currentSoldier||presentedItem==inventory->itemName())return;
        if(handWorld&&handSounds.count(presentedSlot))sounds(handSounds.at(presentedSlot)->stop(handOwner,*handWorld));
        handWorld.reset(); // An old item's skeletal root cannot position the new item.
        presentedItem=inventory->itemName();presentedSlot=inventory->selectedIndex();
        if(auto* item=inventory->selectedItem())zoomView.handOffsetTarget=item->definition().cameraPosition;
        world.currentSoldier->setActiveItemAnimation(presentedItem,std::string("Ub_")+((lower&0x40)?"Lie":(lower&0x20)?"Crouch":"Stand")+"RaiseWeapon"+presentedItem);
    }
    void selectBestHandItem() {
        if(!inventory||!world.currentSoldier||world.currentSoldier->dead())return;
        const uint32_t lower=world.currentSoldier->lowerAnimation()?world.currentSoldier->lowerAnimation()->flags():0;
        inventory->selectBestLoaded(lower,simulationTime(),recoil.remaining);presentHandItem(lower);
    }
    void bindScoutInput(VehicleWeaponFireContext& context,uint64_t poolOwner,const VehicleWeaponDefinition& gun,
                        const SoldierPlayerOwner* holder,std::function<M4()> pose){
        if(holder)context.scoutPlayer=holder->player.id;
        context.placeScoutCamera=[this,poolOwner,&gun,holder,pose=std::move(pose)](int playerId){
            auto& source=hostedKitWorld?*hostedKitWorld:*this;
            const auto* player=holder&&holder->player.id==playerId?holder:source.world.damagePlayer(playerId);
            if(!player)return;
            auto* soldier=player->soldier();
            source.projectiles.placeScoutCamera(poolOwner,gun,pose,soldier?&soldier->state().object:nullptr,
                playerId,player->player.team,source.timer(),source.simulationTime());
        };
    }
    VehicleWeaponFireContext handContext() {
        VehicleWeaponFireContext context;context.inputIndex=world.ticks;context.localHumanPlayer=true;
        context.forwardReloadMessage=[this]{reloadHandMessage(true);};
        // Fire 0xe8278..0xe8300 reads the player camera IObject's absolute
        // transform. Camera::getTransformation applies view shake for drawing.
        context.cameraObjectWorld=world.currentSoldier->cameraObjectWorld();
        context.beforeProjectiles=[this](const std::string& name) {
            auto* definition=world.cameraShakes?world.cameraShakes->find(name):nullptr;
            demand(definition,"Missing hand weapon camera shake");world.currentSoldier->triggerCameraShake(*definition);
        };
        if(inventory&&inventory->selectedItem()){
            auto* item=inventory->selectedItem();
            if(item->firearms().definition().magazineType==2)
                bindScoutInput(context,handWeaponOwners.at(inventory->selectedIndex()),item->firearms().definition(),
                    &world.localPlayerOwner(),[this,item]{return item->firearms().definition().fireInCameraDof?
                        world.currentSoldier->cameraObjectWorld():handWorld.value_or(world.currentSoldier->state().object.worldTransform());});
            context.realizeProjectiles=[this,item](const std::vector<VehicleWeaponShot>& fired){launchHandShots(*item,fired);};
            context.fireChildren=[this,item]{handChildren(hand,*item,*world.currentSoldier,VehicleWeaponEvent::Kind::Muzzle);};
            // This context belongs to the actual local human, satisfying the
            // original Fire+0xe8994..e89c8 player/camera owner gate.
            context.calculateSoldierRecoil=[this,item]{recoil.begin(item->definition(),world.ticks);};
        }
        return context;
    }
    VehicleWeaponFireContext independentHandContext(SoldierPlayerOwner& owner) {
        auto& actor=*owner.soldier();auto& hand=owner.hand;
        auto* item=hand.inventory->selectedItem();demand(item,"Independent Fire context has no selected item");
        const auto& state=item->firearms();
        VehicleWeaponFireContext context;
        demand(hand.actionIndex||state.fakeFire()||state.deviation()<=.009999999776482582f,"Missing bot dispersion input");
        context.inputIndex=hand.actionIndex.value_or(0);
        context.cameraObjectWorld=actor.cameraObjectWorld();
        if(state.definition().magazineType==2)
            bindScoutInput(context,hand.weaponOwners.at(item->definition().itemIndex),state.definition(),&owner,
                [item,&actor]{return item->firearms().definition().fireInCameraDof?
                    actor.cameraObjectWorld():item->objectPose().worldTransform();});
        context.beforeProjectiles=[](const std::string&){}; // Camera shake belongs to the local human.
        context.forwardReloadMessage=[this,&owner]{world.reloadIndependentHand(owner);};
        context.realizeProjectiles=[this,&owner,item](const std::vector<VehicleWeaponShot>& fired){
            for(const auto& shot:fired){
                auto& scene=hostedKitWorld?hostedKitWorld->world:world;
                if(scene.placeItemVehicle(shot,*owner.soldier(),owner.hand.weaponOwners.at(item->definition().itemIndex))){
                    owner.recordWeaponShot(item->firearms().definition());++shots;continue;
                }
                const auto& projectile=catalog.projectiles.at(canonical(shot.projectile));
                // The held kit keeps its original stable projectile pool owner.
                auto& source=!projectile.networkableInfo.empty()&&hostedKitWorld?*hostedKitWorld:*this;
                if(!source.scheduleEagleThrow(owner,item->definition().itemIndex,shot))
                    source.projectiles.spawn(source.catalog.projectiles.at(canonical(shot.projectile)),shot,
                    &owner.soldier()->state().object,source.timer(),source.simulationTime(),
                    owner.hand.weaponOwners.at(item->definition().itemIndex),owner.player.id);
                owner.recordWeaponShot(item->firearms().definition());++shots;
            }
        };
        context.fireChildren=[this,&owner,item]{handChildren(owner.hand,*item,*owner.soldier(),VehicleWeaponEvent::Kind::Muzzle);};
        return context;
    }
    void updateIndependentHandFire(SoldierPlayerOwner& owner,bool released) {
        auto& h=owner.hand;if(!h.inventory||!owner.soldier())return;
        auto* item=h.inventory->selectedItem();if(!item||!item->enabled())return;
        if(!modShotAllowed(owner,item,item->firearms().definition(),ModWeaponStation::Hand))return;
        auto& soldier=*owner.soldier();auto context=independentHandContext(owner);
        const float beforeFire=item->firearms().fireRemaining(),beforeHeat=item->firearms().overheatRemaining();
        const auto beforeSerial=item->firearms().fireSerial();
        // The update reads the CURRENT camera, hand pose and parent velocity,
        // rather than retaining a launch transform from the original press.
        const auto held=item->objectPose().worldTransform();h.world=held;
        item->firearms().fireFromUpdate(held,soldier.state().physics.velocity,-14.729999542236328f,30,&context);
        if(h.sounds.count(h.inventory->selectedIndex()))sounds(h.sounds.at(h.inventory->selectedIndex())->observeInput(
            false,beforeFire,beforeHeat,item->firearms().fireSerial()!=beforeSerial,h.presentationOwner,held));
        if(released){const uint32_t lower=soldier.lowerAnimation()?soldier.lowerAnimation()->flags():0;
            soldier.setActiveItemAnimation(h.inventory->itemName(),(lower&0x40)?"Ub_LieFire":"Ub_Fire");}
    }
    bool scheduleEagleThrow(SoldierPlayerOwner& owner,int slot,const VehicleWeaponShot& fired){
        using Round=VehicleProjectileDefinition::EagleHandRound;
        const auto role=catalog.projectiles.at(canonical(fired.projectile)).eagleHand;
        if(role!=Round::Grenade&&role!=Round::Charge)return false;
        const auto weapon=owner.hand.weaponOwners.at(slot);
        const int player=owner.player.id;
        const auto life=owner.soldier()->worldGridObjectId();
        // The actor owns this scheduled action. Look and velocity at release
        // can differ from the input that began the throw and paid its cost.
        projectiles.scheduleObjectMessage(weapon,(role==Round::Grenade?32.f:14.f)/36.4f,
          [this,player,life,slot,weapon,fired]{
            auto* actor=world.playerOwners_.find(player);
            if(!actor||!actor->soldier()||actor->soldier()->dead()||actor->soldier()->worldGridObjectId()!=life)return;
            const auto key=actor->hand.weaponOwners.find(slot);
            if(key==actor->hand.weaponOwners.end()||key->second!=weapon)return;
            const auto& gun=catalog.weapons.at(canonical(fired.weapon));
            auto thrown=fired;const auto eye=actor->soldier()->cameraObjectWorld();
            V3 direction=simd_normalize(eye.columns[2].xyz+V3{0,.5f,0});
            const auto right=simd_normalize(simd_cross(eye.columns[1].xyz,direction));
            const auto up=simd_cross(direction,right);
            thrown.world=eye;
            thrown.world.columns[0].xyz=right;thrown.world.columns[1].xyz=up;thrown.world.columns[2].xyz=direction;
            thrown.world.columns[3].xyz=actor->hand.world.value_or(eye).columns[3].xyz+.1f*direction;
            thrown.barrelWorld=thrown.world;
            thrown.velocity=direction*gun.velocity;
            projectiles.spawn(catalog.projectiles.at(canonical(thrown.projectile)),thrown,&actor->soldier()->state().object,
                timer(),simulationTime(),weapon,player);
        });
        return true;
    }
    void launchHandShots(HandWeaponState& item,const std::vector<VehicleWeaponShot>& fired) {
        if(fired.empty())return;
        // Fire() marks returned batches after synchronous realization; ignore
        // duplicate delivery if another caller hands an already consumed batch.
        if(fired.front().realized){
            demand(std::all_of(fired.begin(),fired.end(),[](const auto& shot){return shot.realized;}),"Mixed realized hand shot batch");return;
        }
        auto& soldier=*world.currentSoldier;
        for(const auto& shot:fired){
            if(!world.placeItemVehicle(shot,soldier,handWeaponOwners.at(item.definition().itemIndex))&&
               !scheduleEagleThrow(world.localPlayerOwner(),item.definition().itemIndex,shot))
                projectiles.spawn(catalog.projectiles.at(shot.projectile),shot,&soldier.state().object,timer(),simulationTime(),
                    handWeaponOwners.at(item.definition().itemIndex),world.player.id);
            ++shots;
        }
    }
    void handChildren(const PlayerHandOwnership& owner,const HandWeaponState& item,const SoldierPreview& actor,
            VehicleWeaponEvent::Kind kind) {
        if(!owner.world||!world.weaponEvent)return;
        const auto& children=item.firearms().definition().childEffects;
        const auto& pose=item.objectPose();
        const auto held=pose.parent()==&actor.state().object?pose.worldTransform():*owner.world;
        for(size_t n=0;n<children.size();++n){
            VehicleWeaponEvent event;
            event.kind=kind;event.owner=owner.presentationOwner|uint64_t(n+1);event.effect=children[n].effect;
            event.world=originalMatrixMultiply(children[n].relative,held);
            // Remote emitters carry their own velocity and use the world camera.
            if(&actor==world.currentSoldier)event.emitterParent={WeaponEffectParent::Kind::Soldier};
            event.velocity=actor.state().physics.velocity;emit(event);
        }
    }
    void stopIndependentHand(const SoldierPlayerOwner& owner){
        const auto& hand=owner.hand;
        if(!hand.inventory||!hand.world)return;
        const auto found=hand.inventory->items().find(hand.presentedSlot);
        if(found==hand.inventory->items().end())return;
        if(auto* soldier=owner.soldier())handChildren(hand,*found->second,*soldier,VehicleWeaponEvent::Kind::MuzzleStop);
        if(auto s=hand.sounds.find(hand.presentedSlot);s!=hand.sounds.end())
            sounds(s->second->stop(hand.presentationOwner,*hand.world));
    }
    void presentIndependentHandItem(SoldierPlayerOwner& owner){
        auto& h=owner.hand;auto& soldier=*owner.soldier();
        auto* item=h.inventory?h.inventory->selectedItem():nullptr;
        if(!item||h.presentedItem==h.inventory->itemName())return;
        stopIndependentHand(owner);h.world.reset();
        h.presentedItem=h.inventory->itemName();h.presentedSlot=h.inventory->selectedIndex();
        h.zoom.handOffsetTarget=item->definition().cameraPosition;
        const auto lower=soldier.lowerAnimation()?soldier.lowerAnimation()->flags():0;
        soldier.setActiveItemAnimation(h.presentedItem,std::string("Ub_")+((lower&0x40)?"Lie":(lower&0x20)?"Crouch":"Stand")+"RaiseWeapon"+h.presentedItem);
    }
    void alternateHand(SoldierPlayerOwner& owner){
        auto& actor=*owner.soldier();auto& held=owner.hand;
        const auto lower=actor.lowerAnimation()?actor.lowerAnimation()->flags():0u;
        if(actor.dead()||(lower&2))return;
        actor.recoveryState().beginMessage();
        auto* item=held.inventory?held.inventory->selectedItem():nullptr;
        if(!item)return;
        const auto name=canonical(held.inventory->itemName());
        if(held.inventory->hasEagleDetonatorSelected()&&item->ready()){
            projectiles.queueEagleDetonation(held.weaponOwners.at(held.inventory->selectedIndex()));
            return;
        }
        if(!held.inventory->usesEagleEquipment()&&item->ready()&&(name=="exppack"||name=="detonator")){
            if(item->canChange(held.recoil.remaining)){
                const int target=name=="exppack"?11:4;
                held.inventory->select(target,lower,simulationTime(),held.recoil.remaining);
                if(target==4&&held.inventory->selectedItem()&&canonical(held.inventory->itemName())!="exppack")
                    held.inventory->select(11,lower,simulationTime(),held.recoil.remaining);
            }
        }else{
            VehicleWeaponFireContext context;context.localHumanPlayer=!owner.bot;
            item->alternateFire(true,true,&context);
            if(const auto rule=lockRules(item->firearms().definition().projectile,ModWeaponStation::Hand);
                rule&&rule->requireScope&&item->zoom().savedFieldOfView()<=0)modLocks.erase(owner.player.id);
        }
        if(owner.bot)presentIndependentHandItem(owner);else presentHandItem(lower);
    }
    void updateHandFire(bool released) {
        if(!inventory||!world.currentSoldier)return;
        auto* item=inventory->selectedItem();if(!item||!item->enabled())return;
        if(!modShotAllowed(world.localPlayerOwner(),item,item->firearms().definition(),ModWeaponStation::Hand))return;
        auto& soldier=*world.currentSoldier;auto context=handContext();
        const float beforeFire=item->firearms().fireRemaining(),beforeHeat=item->firearms().overheatRemaining();
        const auto beforeSerial=item->firearms().fireSerial();
        item->firearms().fireFromUpdate(handWorld.value_or(soldier.cameraWorld()),
            soldier.state().physics.velocity,-14.729999542236328f,30,&context);
        if(handWorld&&handSounds.count(inventory->selectedIndex()))
            sounds(handSounds.at(inventory->selectedIndex())->observeInput(false,beforeFire,beforeHeat,item->firearms().fireSerial()!=beforeSerial,handOwner,*handWorld));
        // FireArms0xe7244..e7288 calls Fire before BFSoldier::triggerFireAnimation.
        if(released){const uint32_t lower=soldier.lowerAnimation()?soldier.lowerAnimation()->flags():0;
            soldier.setActiveItemAnimation(inventory->itemName(),(lower&0x40)?"Ub_LieFire":"Ub_Fire");}
    }
    bool forwardMedPack(SoldierPreview& user,const HandWeaponState& item){
        const auto& state=item.firearms();
        if(state.ammo()<=int(state.definition().reloadTime))return true;
        const auto* ownTemplate=user.soldierTemplate();
        auto target=[ownTemplate](SoldierPreview& actor){
            const auto* definition=actor.soldierTemplate();
            // Render actors retain per-life copies of the same named ObjectTemplate.
            if(ownTemplate&&definition&&ownTemplate->name==definition->name)definition=ownTemplate;
            return SoldierHealingTarget{reinterpret_cast<uintptr_t>(&actor.state().object),reinterpret_cast<uintptr_t>(definition),
                actor.state().object.worldPosition(),actor.obstacleArmor(),[&actor](float damage){actor.heal(-damage);}};
        };
        auto self=target(user);
        std::vector<SoldierHealingTarget> candidates;
        for(auto* actor:world.collisions.soldierRootsInSphere(self.position,healing.distance)){
            if(&actor->state().object==&user.state().object)continue;
            demand(ownTemplate&&actor->soldierTemplate(),"Medic target needs its authored soldier template");
            candidates.push_back(target(*actor));
        }
        float fraction=0;
        if(!originalUseMedPack(healing,self,candidates,&fraction))return false;
        user.recoveryState().healed(fraction);return true;
    }
    void reloadSoldierHand(SoldierPreview& soldier,PlayerHandOwnership& owner,bool localHumanPlayer,const std::optional<M4>& pose) {
        if(!owner.inventory)return;
        const uint32_t lower=soldier.lowerAnimation()?soldier.lowerAnimation()->flags():0;
        if(soldier.dead()||(lower&2))return;
        soldier.recoveryState().beginMessage();auto* item=owner.inventory->selectedItem();
        if(item&&item->enabled()){
            const bool started=item->reload(localHumanPlayer);auto& state=item->firearms();
            if(started&&pose&&!state.definition().soundScripts.empty()){GameplaySoundEvent e;e.owner=owner.presentationOwner;e.performance=state.definition().soundScripts.front();e.patches={1};e.pose=*pose;e.position=pose->columns[3].xyz;if(world.weaponSound)world.weaponSound(e);}
            // startedReloading0xee528 compares timer and authored duration,
            // after item forwarding; it is not a "reload succeeded" Boolean.
            if(state.reloadRemaining()==state.definition().reloadTime)soldier.triggerReloadAnimation();
        }
    }
    bool usePrimaryPack(SoldierPreview& soldier,HandWeaponState& item,const RespawnPlayer& owner,const SoldierInventory& inventory){
        const auto name=canonical(item.definition().name);
        if(name=="medpack")return forwardMedPack(soldier,item);
        if(name!="repairpack")return false;
        const auto& state=item.firearms();
        auto& targetWorld=hostedKitWorld?hostedKitWorld->world:world;
        return forwardRepairPackMessage(state.ammo(),state.definition().reloadTime,[&]{
            auto result=targetWorld.useOwnedRepairPack(soldier,repair,owner,&inventory);
            if(result.repairedFraction)soldier.recoveryState().repaired(*result.repairedFraction);
            return bool(result);
        });
    }
    void reloadHandMessage(bool localHumanPlayer=true){
        if(world.currentSoldier)reloadSoldierHand(*world.currentSoldier,hand,localHumanPlayer,handWorld);
    }
    void handInput(const JeepLiveInput& in) {
        if(!world.currentSoldier)return;
        if(!inventory){if(in.pickup)pickupKit(world.localPlayerOwner(),*this);return;}
        auto& soldier=*world.currentSoldier;auto* item=inventory->selectedItem();
        const bool active=(!world.driving()||world.personalWeaponSeat())&&!soldier.dead();
        if(!active) {
            if(handWasActive&&item){item->disable(simulationTime());if(handWorld&&handSounds.count(inventory->selectedIndex()))sounds(handSounds.at(inventory->selectedIndex())->stop(handOwner,*handWorld));}
            handWasActive=false;return;
        }
        if(item&&!item->enabled())item->enable(simulationTime());
        const uint32_t lower=soldier.lowerAnimation()?soldier.lowerAnimation()->flags():0;
        handWasActive=true;presentHandItem(lower);
        // Pickup is a GameServer trigger, not a BFSoldier message: it keeps
        // its own fire/recoil gate even when the stance rejects messages.
        if(lower&2){if(in.pickup)pickupKit(world.localPlayerOwner(),*this);return;}
        auto& recovery=soldier.recoveryState();
        // GameServer::checkPlayerTriggers0x3f63e0: primary6, alternate7,
        // pickup, reload9, then numbered item messages10..17. In particular,
        // primary targets the previously equipped item on a selection tick.
        if(in.fire&&inventory->eaglePlunger()){
            if(inventory->eagleChargeModeReady(simulationTime())&&item&&item->ready())
                projectiles.queueEagleDetonation(handWeaponOwners.at(inventory->selectedIndex()));
        }else if(in.fire&&inventory->eagleChargeModeReady(simulationTime())&&
                 (!item||modShotAllowed(world.localPlayerOwner(),item,item->firearms().definition(),ModWeaponStation::Hand))) {
            recovery.beginMessage();
            item=inventory->selectedItem();
            if(item&&item->enabled()) {
                auto& state=item->firearms();
                if(state.definition().magazineType==1) {
                    auto consume=[&]{
                        // Fire0xe80d8..e8148 starts performance0 patches0/5
                        // BEFORE the magType1 resource subtraction. This is a
                        // real fire sound cycle without a projectile.
                        if(state.ammo()>0&&handWorld&&handSounds.count(inventory->selectedIndex()))
                            sounds(handSounds.at(inventory->selectedIndex())->observeInput(true,state.fireRemaining(),state.overheatRemaining(),true,handOwner,*handWorld));
                        item->consumeResource();
                    };
                    if(usePrimaryPack(soldier,*item,world.player,*inventory))consume();
                }else{
                    // The retained ExpPack weapon owns this detonator's pool.
                    if(canonical(presentedItem)=="detonator"&&item->primaryReady()){
                        auto pack=inventory->items().find(4);
                        if(pack!=inventory->items().end()&&canonical(pack->second->definition().name)=="exppack")
                            projectiles.detonateWeaponPool(handWeaponOwners.at(4));
                    }
                    auto context=handContext();
                    const float beforeFire=state.fireRemaining(),beforeHeat=state.overheatRemaining();
                    const auto beforeSerial=state.fireSerial();
                    item->fire(state.definition().fireInCameraDof||handWorld.has_value(),!world.placementObstructed(state.definition(),soldier),
                        handWorld.value_or(soldier.cameraWorld()),soldier.state().physics.velocity,-14.729999542236328f,30,&context);
                    if(inventory->hasEagleDetonatorSelected()&&state.fireSerial()!=beforeSerial&&
                       (inventory->shells()<2||projectiles.liveOwnedProjectiles(handWeaponOwners.at(inventory->selectedIndex()))>=3))
                        inventory->selectEaglePlunger(true,simulationTime());
                    if(handWorld&&handSounds.count(inventory->selectedIndex()))
                        sounds(handSounds.at(inventory->selectedIndex())->observeInput(state.reloadRemaining()<=0,beforeFire,beforeHeat,state.fireSerial()!=beforeSerial,handOwner,*handWorld));
                }
            }
        }else if(item&&item->firearms().definition().magazineType!=1&&handWorld&&handSounds.count(inventory->selectedIndex())){
            auto& state=item->firearms();
            sounds(handSounds.at(inventory->selectedIndex())->observeInput(false,state.fireRemaining(),state.overheatRemaining(),false,handOwner,*handWorld));
        }
        if(in.altFire)alternateHand(world.localPlayerOwner());
        if(in.pickup)pickupKit(world.localPlayerOwner(),*this);
        if(in.reload)reloadHandMessage();
        if(in.seat>0&&in.seat<=(inventory->usesEagleEquipment()?10:8)){
            recovery.beginMessage();inventory->selectNumbered(in.seat,lower,simulationTime(),recoil.remaining);
            presentHandItem(lower);
        }
    }
    void inputMount(Mount& m,VehicleDynamics& body,const M4& pose,size_t station,SoldierPlayerOwner* shooter,
            const std::optional<M4>& camera,std::optional<uint32_t> index,bool primary,bool alternate,bool reload,bool fromUpdate=false){
        const auto& definition=m.state.definition();
        uint32_t priorReload=m.state.reloadSerial();if(reload)m.state.reload();
        bool held=shooter&&(definition.input=="c_pifire"?primary:definition.input=="c_pialtfire"?alternate:false);
        const bool allowed=!(held||fromUpdate)||!shooter||!projectiles.modWeaponLockRules||
            modShotAllowed(*shooter,&body.graph.nodes.at(station)->object,definition,mountedStation(body));
        if(!allowed){
            if(definition.input=="c_pifire")primary=false;else alternate=false;
            held=false;
        }
        float priorFire=m.state.fireRemaining(),priorOverheat=m.state.overheatRemaining();
        VehicleWeaponFireContext context;context.inputIndex=index.value_or(0);
        const auto& rootTemplate=body.graph.model.nodes.front();
        context.projectileSourceTemplate=rootTemplate.authoredName.empty()?rootTemplate.name:rootTemplate.authoredName;
        context.localHumanPlayer=shooter&&!shooter->bot;
        demand(!held||index||definition.projectile.empty()||m.state.fakeFire()||m.state.deviation()<=.009999999776482582f,
            "Dispersed mounted shot requires the player's actual input index");
        context.cameraObjectWorld=camera;
        if(definition.magazineType==2)
            bindScoutInput(context,m.owner,definition,shooter,[&]{return definition.fireInCameraDof?camera.value_or(pose):pose;});
        if(shooter)context.beforeProjectiles=[this,shooter](const std::string& name){
            if(shooter->bot)return; // Fire checks the local human player before applying camera shake.
            auto* definition=world.cameraShakes?world.cameraShakes->find(name):nullptr;
            demand(definition,"Live weapon requires its recovered camera shake definition");
            shooter->soldier()->triggerCameraShake(*definition);
        };
        context.applyFiringAcceleration=[&]{
            if(body.graph.nodes.front()->mobile){
                auto acceleration=originalWeaponFiringAcceleration(definition,pose);
                if(definition.firingAcceleration>0){body.body.sleepiness=body.parameters.framesBeforeSleep;
                    body.body.angular.addAcceleration(body.body.linear,pose.columns[3].xyz-body.graph.nodes.front()->object.worldPosition(),acceleration);}
            }
        };
        context.startBarrelEffect=[&](const VehicleWeaponShot& shot){
            VehicleWeaponEvent effect;effect.kind=VehicleWeaponEvent::Kind::Muzzle;
            effect.owner=m.owner|uint64_t(shot.barrel+1);
            effect.emitterParent={WeaponEffectParent::Kind::Vehicle,m.model};
            effect.effect=shot.barrelEffect;effect.world=shot.barrelWorld;
            effect.velocity=rootTangentSpeed(effect.world.columns[3].xyz,body.graph.nodes.front()->object.worldPosition(),body.body.linear.velocity,body.body.angular.velocity);
            emit(effect);
        };
        context.realizeProjectiles=[&](const std::vector<VehicleWeaponShot>& fired){m.syncDummies();for(const auto& shot:fired){
            if(shot.guidedControl){
                const size_t created=world.bodies.size();
                auto profile=projectiles.modProjectileProfile?projectiles.modProjectileProfile(shot.projectile):std::nullopt;
                if(profile)bindModShot(*profile,shooter->player.id,shot);
                if(world.launchGuidedVehicle(m.model,m.node,*shooter,catalog.guidedTargets.at(shot.projectile),shot,simulationTime())){
                    if(profile)launchedFollowers.emplace(created,*profile);
                    shooter->recordWeaponShot(definition);++shots;
                }
                continue;
            }
            auto id=projectiles.spawn(catalog.projectiles.at(shot.projectile),shot,&shooter->soldier()->state().object,timer(),simulationTime(),m.owner,shooter->player.id);
            shooter->recordWeaponShot(definition);++shots;
            world.setCameraTrace(m.model,station,id);
        }};
        context.fireChildren=[&]{children(m,VehicleWeaponEvent::Kind::Muzzle);};
        const auto beforeSerial=m.state.fireSerial();
        if(shooter&&m.delayedShooter==shooter){m.delayedCamera=camera;m.delayedInputIndex=index;}
        // PCO input forwards both message channels in order. The firearm
        // records each timestamp even when setInputFire selects the other.
        if(fromUpdate){if(allowed)m.state.fireFromUpdate(pose,body.body.linear.velocity,body.parameters.gravity,30,&context);}
        else {
            if(shooter&&primary)m.state.triggerMessage(false,pose,body.body.linear.velocity,body.parameters.gravity,30,&context);
            if(shooter&&alternate)m.state.triggerMessage(true,pose,body.body.linear.velocity,body.parameters.gravity,30,&context);
            if(shooter&&held&&m.state.delayedFirePending()){
                m.delayedShooter=shooter;m.delayedCamera=camera;m.delayedInputIndex=index;m.delayedStation=station;
            }
        }
        sounds(m.sound.observeInput(held&&m.state.reloadRemaining()<=0,priorFire,priorOverheat,m.state.fireSerial()!=beforeSerial,m.owner,pose));
        reloadSound(m,priorReload,pose);
    }
#include "jeep_live_eagle_weapons.inc"
    void input(const JeepLiveInput& in){
        updateModAiming();
        handInput(in);
        auto active=world.drivenModel();
        const auto activeOwner=world.occupiedControlNode();
        const size_t count=mounts.size();
        for(size_t mountIndex=0;mountIndex<count;++mountIndex){auto& m=*mounts[mountIndex];auto& body=*world.bodies[m.model];if(m.removed)continue;
            auto pose=body.graph.nodes[m.node]->object.worldTransform();
            if(body.inItemInventory){sounds(m.sound.stop(m.owner,pose));continue;}
            if(body.removed()||body.destroyed(m.node)){sounds(m.sound.stop(m.owner,pose));m.removed=true;continue;}
            auto pco=body.graph.modelIndex.controlOwner(m.node);
            bool selected=active==m.model&&pco&&world.occupiedControlNode()==pco&&world.currentSoldier&&!world.currentSoldier->dead();
            if(m.state.definition().eagleMount){eagleWeaponInput(m,in,selected);continue;}
            if(!selected&&m.independentInput&&pco&&world.hostedPlacements&&world.hostedPlacements->seatOccupied(body.graph,*pco))continue;
            m.independentInput=false;
            inputMount(m,body,pose,pco.value_or(0),selected?&world.localPlayerOwner():nullptr,
                selected?std::optional<M4>{world.cameraObjectWorld()}:std::nullopt,world.ticks,in.fire,in.altFire,selected&&in.reload);
        }
        // PCO input updates deviation after fire, before child controls. An
        // unoccupied gun retains its deviation until it receives player input.
        for(auto& item:mounts){auto& m=*item;if(m.removed||active!=m.model)continue;
            auto& body=*world.bodies[m.model];auto owner=body.graph.modelIndex.controlOwner(m.node);
            if(owner&&owner==activeOwner&&!body.destroyed(*owner)&&world.currentSoldier&&!world.currentSoldier->dead())m.state.updateInputDeviation();
        }
    }
    void moveMuzzles(VehicleWeaponEvent::Kind kind=VehicleWeaponEvent::Kind::MuzzleMove){
        for(auto& item:mounts){auto& m=*item;if(m.removed||world.bodies[m.model]->inItemInventory)continue;const auto& definition=m.state.definition();
            auto& body=*world.bodies[m.model];auto pose=body.graph.nodes[m.node]->object.worldTransform();
            if(kind==VehicleWeaponEvent::Kind::MuzzleMove){VehicleWeaponEvent soundMove;soundMove.kind=VehicleWeaponEvent::Kind::WeaponSoundMove;soundMove.owner=m.owner;soundMove.world=pose;emit(soundMove);}
            children(m,kind);
            if(definition.barrelEffect.empty())continue;
            for(size_t n=0;n<definition.muzzles.size();++n){VehicleWeaponEvent e;e.kind=kind;e.owner=m.owner|uint64_t(n+1);
                e.emitterParent={WeaponEffectParent::Kind::Vehicle,m.model};
                e.world=originalMatrixMultiply(placementTransform(definition.muzzles[n].position,V3{0,0,0}),pose);
                e.velocity=rootTangentSpeed(e.world.columns[3].xyz,body.graph.nodes.front()->object.worldPosition(),body.body.linear.velocity,body.body.angular.velocity);emit(e);}
        }
    }
    void ejectHandClip(SoldierPreview& soldier,PlayerHandOwnership& owner,const std::optional<M4>& pose){
        if(!owner.inventory)return;
        const uint32_t lower=soldier.lowerAnimation()?soldier.lowerAnimation()->flags():0;
        // BFSoldier::handleMessage(8) retains the shared dead/lower stance gate
        // before forwarding to the equipped item (0xda33c/0xda9bc).
        if(soldier.dead()||(lower&2))return;
        soldier.recoveryState().beginMessage();
        auto* item=owner.inventory->selectedItem();if(!item||!item->enabled())return;
        auto& state=item->firearms();
        if(state.ejectClip()&&pose&&!state.definition().soundScripts.empty()){
            GameplaySoundEvent e;e.owner=owner.presentationOwner;e.performance=state.definition().soundScripts.front();e.patches={6};
            e.pose=*pose;e.position=pose->columns[3].xyz;if(world.weaponSound)world.weaponSound(e);
        }
        // startedEjecting0xee4e8 tests exact equality, not positive duration.
        if(state.ejectRemaining()==state.definition().ejectClipTime)
            soldier.setActiveItemAnimation(owner.inventory->itemName(),(lower&0x40)?"Ub_LieEjectClip":"Ub_StandEjectClip");
    }
    void update(){
        retireRemovedVehicles();
        updateLocalHand();updateWorld();
    }
    void retireRemovedVehicles(){
        // A queued Object::destroy has already made its root ineligible;
        // its FireArms teardown belongs to the ObjectManager removal drain.
        for(size_t model=0;model<supplyMounts.size();++model)
            if(world.bodies[model]->removed()&&!world.bodies[model]->inItemInventory&&!world.bodies[model]->graph.nodes.front()->object.destroyed){removeVehicle(model);world.unregisterVehicleIdentities(model);}
    }
    void updateLocalHand(){
        if(inventory){VehicleWeaponUpdateCallbacks callbacks;
            callbacks.fire=[this](bool released){updateHandFire(released);};
            callbacks.selectBestLoadedWeapon=[this]{selectBestHandItem();};
            callbacks.forwardReloadMessage=[this]{reloadHandMessage(false);};
            inventory->update(1.f/30,30,[this]{if(world.currentSoldier)ejectHandClip(*world.currentSoldier,hand,handWorld);},&callbacks);auto* item=inventory->selectedItem();
            if(handWasActive&&item&&handWorld) {
                if(handSounds.count(inventory->selectedIndex()))sounds(handSounds.at(inventory->selectedIndex())->update(1.f/30,30,item->firearms().ammo(),handOwner,*handWorld));
                VehicleWeaponEvent move;move.kind=VehicleWeaponEvent::Kind::WeaponSoundMove;move.owner=handOwner;move.world=*handWorld;emit(move);
                handChildren(hand,*item,*world.currentSoldier,VehicleWeaponEvent::Kind::MuzzleMove);
            }
        }
    }
    void updateWorld(){
        world.updateStaticSupplies([&](size_t model,size_t index){
            auto found=mountNodes.find({model,index});if(found==mountNodes.end())return;
            auto& m=*found->second;if(m.removed||world.bodies[model]->inItemInventory)return;auto prior=m.state.reloadSerial();
            VehicleWeaponUpdateCallbacks callbacks;
            callbacks.fire=[&](bool){
                auto& body=*world.bodies.at(m.model);
                auto camera=m.delayedCamera;
                if(m.delayedShooter&&!m.delayedShooter->bot&&world.driving())camera=world.cameraObjectWorld();
                inputMount(m,body,body.graph.nodes.at(m.node)->object.worldTransform(),m.delayedStation,
                    m.delayedShooter,camera,m.delayedInputIndex,false,false,false,true);
                m.delayedShooter=nullptr;m.delayedCamera.reset();m.delayedInputIndex.reset();
            };
            // The original final-round selection branch requires BFSoldier
            // parent. Mounted FireArms have a vehicle parent, so no item switch.
            callbacks.selectBestLoadedWeapon=[]{};
            callbacks.destroyVehicleWhenNoAmmo=[&]{
                if(world.conquest&&!world.conquest->playing())return;
                auto& body=*world.bodies.at(m.model);
                if(body.graph.model.nodes.front().type=="playercontrolobject")
                    world.damageVehicle(body,0,10000000000.f,V3{0,0,0},{});
            };
            m.state.update(1.f/30,30,{},&callbacks);
            m.syncDummies();
            auto& node=world.bodies[m.model]->graph.nodes[m.node]->object;
            if(m.state.definition().recoilSpeed>0){node.relative=m.state.recoilTransform(node.relativeTransform(),m.restTranslation);node.updatePoseFlags(0x00500020);}
            reloadSound(m,prior,node.worldTransform());
            sounds(m.sound.update(1.f/30,30,m.state.ammo(),m.owner,world.modelWorld(m.model,m.node)));
        });
        if(!launchedFollowers.empty()&&projectiles.modRunningEngines){
            const auto engines=projectiles.modRunningEngines();
            for(auto it=launchedFollowers.begin();it!=launchedFollowers.end();){
                auto& body=*world.bodies.at(it->first);
                if(body.removed()||body.destroyed(0)){it=launchedFollowers.erase(it);continue;}
                projectiles.updateModControlledPco(body,it->second,engines);
                ++it;
            }
        }
        moveMuzzles();projectiles.updateNormal(1.f/30,timer(),simulationTime());
    }
};
void JeepLiveWorld::WeaponsDeleter::operator()(Weapons* value) const {delete value;}
JeepLiveWorld::~JeepLiveWorld(){
    if(auto emitted=emittedObjects.lock())emitted->disconnectWorld();
    damageFeedbackLifetime_.reset();
    weaponEvent={};weaponSound={};weapons.reset();
    // Dispose attached corpses while every parent graph still exists.
    for(auto& corpse:retainedSoldiers_){unregisterOwnedObjectIdentity(corpse->state().object);collisions.removeSoldier(*corpse);if(soldierRemoved)soldierRemoved(*corpse);}
    retainedSoldiers_.clear();
    for(const auto& owner:playerOwners_.records())if(owner->bot&&owner->soldier()){unregisterOwnedObjectIdentity(owner->soldier()->state().object);collisions.removeSoldier(*owner->soldier());if(soldierRemoved)soldierRemoved(*owner->soldier());owner->releaseOwnedSoldier();}
    if(objectIdentities)for(const auto& [object,entry]:vehicleIdentities){(void)object;objectIdentities->unregisterObject(entry);}
}
VehicleWeaponState* JeepLiveWorld::mountedFirearm(const VehicleCollisionGraph& graph,size_t node) const {
    if(!weapons)return nullptr;
    const auto model=weapons->modelIndices.find(&graph);
    if(model==weapons->modelIndices.end())return nullptr;
    const auto mount=weapons->mountNodes.find({model->second,node});
    return mount!=weapons->mountNodes.end()&&!mount->second->removed?&mount->second->state:nullptr;
}
unsigned JeepLiveWorld::refillMountedWeapon(const VehicleCollisionGraph& graph,size_t node,unsigned amount,SoldierPreview* occupant){
    const size_t model=weapons->modelIndices.at(&graph);
    auto* mount=weapons->mountNodes.at({model,node});
    demand(!mount->removed,"Mounted refill requires its live firearm");
    return weapons->refill(*mount,amount,occupant);
}
bool JeepLiveWorld::supportsIndependentVehicleWeapons(const VehicleCollisionGraph& graph,size_t station) const {
    bool supported=true;
    forEachMountedWeapon(graph,station,[&](size_t node,const std::string& type){
        if(type!="firearms"||!mountedFirearm(graph,node))supported=false;
    });
    return supported;
}
bool JeepLiveWorld::mountedWeaponForwardsControlMessage(const VehicleCollisionGraph& graph,size_t node) const {
    const auto* gun=mountedFirearm(graph,node);
    demand(gun,"Mounted equipment message requires the registered FireArms");
    const float fire=gun->fireRemaining();
    // 0xe7b48..0xe7b5c includes equality; isReadyToUse at 0xee0a8 does not.
    return !(gun->ejectRemaining()>0||gun->reloadRemaining()>0||gun->overheatRemaining()>0||
        (fire>0&&fire<=1.f/gun->definition().roundsPerSecond)||gun->delayedFirePending());
}
void JeepLiveWorld::inputIndependentVehicleWeapons(SoldierPlayerOwner& owner,VehicleCollisionGraph& graph,size_t station,
        const M4& camera,std::optional<uint32_t> index){
    demand(owner.bot&&owner.player.alive&&owner.soldier()&&!owner.soldier()->dead()&&
        owner.controlledObject()==&graph.nodes.at(station)->object,"Mounted weapon input requires the occupying BFPlayer");
    forEachMountedWeapon(graph,station,[&](size_t node,const std::string& type){
        demand(weapons&&type=="firearms","Mounted input requires a configured FireArms component");
        const size_t model=weapons->modelIndices.at(&graph);
        auto& mount=*weapons->mountNodes.at({model,node});auto& body=*bodies.at(model);
        if(mount.removed||body.removed()||body.destroyed(node))return;
        mount.independentInput=true;
        weapons->inputMount(mount,body,graph.nodes[node]->object.worldTransform(),station,&owner,camera,index,
            owner.aiInput.test(8),owner.aiInput.test(23),owner.aiInput.test(24));
    });
    forEachMountedWeapon(graph,station,[&](size_t node,const auto&){
        if(auto* firearm=mountedFirearm(graph,node))firearm->updateInputDeviation();
    });
}
void JeepLiveWorld::registerVehicleWeapons(size_t model){if(weapons)weapons->registerVehicle(model);}
void JeepLiveWorld::removeVehicleWeapons(size_t model){if(weapons)weapons->removeVehicle(model);unregisterVehicleIdentities(model);}
void JeepLiveWorld::configureWeapons(const VehicleWeaponCatalog& catalog,const AnimationRandom& random,const std::function<double()>& exactTime,ParticleRandom* effectsRandom,ObjectIdentityRegistry* identities){
    demand(!weapons,"Weapons already configured");bindVehicleIdentities(identities);
    for(const auto& [name,gun]:catalog.weapons){
        if(gun.magazineType!=3)continue;
        const auto found=vehicleCatalog.weaponTargets.find(gun.projectile);
        if(found==vehicleCatalog.weaponTargets.end()||found->second.nodes.empty())continue;
        const auto& root=found->second.nodes.front();
        itemPlacements[{name,gun.projectile}]=ModItemPlacement{gun.projectile,gun.projectilePosition,
            gun.noFireCloseToVehicle?3.f:0.f,root.properties.count("canconverttoammo")&&root.scalar("canconverttoammo")!=0?2.f:0.f,0,{}};
    }
    weapons.reset(new Weapons(*this,catalog,random,exactTime,effectsRandom,objectIdentities));
    if(!suppliesConfigured)configureSupplies(random);
}
const ModWeaponLock& JeepLiveWorld::modWeaponLock() const{
    static const ModWeaponLock idle;
    if(!weapons||!player.alive)return idle;
    const auto i=weapons->modLocks.find(player.id);
    return i==weapons->modLocks.end()?idle:i->second.state;
}
std::vector<V3> JeepLiveWorld::friendlyMinePositions() const {
    return weapons?weapons->projectiles.friendlyMinePositions(player.team):std::vector<V3>{};
}
VehicleProjectileWorld& JeepLiveWorld::weaponProjectiles(){
    demand(bool(weapons),"Weapon projectile manager is not configured");
    return weapons->projectiles;
}
std::optional<VehicleProjectileWorld::AiInitialization> JeepLiveWorld::initializeAiWeaponProjectile(
    const VehicleWeaponDefinition& definition,double aiTime){
    demand(bool(weapons),"AI IWeapon initialization requires the actual world projectile manager");
    if(definition.guidedControlTarget)return {}; // createProjectile0xea0c8 rejects PCO, separately created by fireBarrel.
    return weapons->projectiles.initializeAiWeaponProjectile(definition,aiTime,weapons->simulationTime());
}
std::vector<SupplyWeapon> JeepLiveWorld::soldierSupplyWeapons(){
    std::vector<SupplyWeapon> out;if(!weapons||!weapons->inventory||!weapons->inventory->kit())return out;
    // pickupKit removes first Kit child repeatedly; addItem's +0x16c
    // dispatch is BFSoldier::addWeapon0xde774, which appends. kit.priority
    // retains that authored HandFireArms child order, unlike items' slot map.
    for(int slot:weapons->inventory->kit()->priority){
        auto found=weapons->inventory->items().find(slot);if(found==weapons->inventory->items().end())continue;
        auto* item=found->second.get();
        out.push_back({item->firearms().definition().ammoType,[this,item](unsigned amount){
            return item->firearms().reloadAmmo(amount,[this]{weapons->reloadHandMessage();},[this]{if(currentSoldier)currentSoldier->triggerRefillAmmoSound();});
        }});
    }
    return out;
}
std::vector<SupplyTarget> JeepLiveWorld::vehicleSupplyTargets(ObjectNode& depot,float radius){
    std::vector<SupplyTarget> out;
    const auto active=drivenModel(),controlled=occupiedControlNode();
    // ObjectManager::addPco keys the registry by original object ID. Model
    // roots retain creation order; nested PCOs are rejected by workOnVehicles.
    for(size_t model=0;model<bodies.size();++model){
        auto& body=*bodies[model];auto& graph=body.graph;auto& root=graph.nodes.front()->object;
        if(body.removed()||root.parent||graph.model.nodes.front().type!="playercontrolobject")continue;
        // Use the exact original 3D check before building any per-mount
        // callbacks. Most aircraft and vehicles are outside each depot.
        if(!withinSupplyRadius(depot,root,radius))continue;
        SupplyTarget target;target.object=&root;target.soldier=false;target.playerControlTemplate=true;
        target.team=vehicleRootTeam(body);
        target.templateName=graph.model.name;
        if(const auto lifetime=unusedVehicles.find(model);lifetime!=unusedVehicles.end())
            target.pcoRepairField19c=lifetime->second.remaining;
        if(auto* armor=body.armorFor(0)){
            target.hitpoints=armor->hitpoints;target.maxHitpoints=armor->maxHitpoints;
            target.heal=[armor](float amount){armor->heal(amount);};
        }
        if(weapons)for(auto* mount:weapons->supplyMounts[model])if(!mount->removed){
            target.weapons.push_back({mount->state.definition().ammoType,[this,mount,active,controlled](unsigned amount){
                // FireArms::checkIfToTriggerRefillSound uses its nearest PCO player.
                const bool occupied=active==mount->model&&controlled==bodies[mount->model]->graph.modelIndex.controlOwner(mount->node);
                return weapons->refill(*mount,amount,occupied?currentSoldier:nullptr);
            }});
        }
        out.push_back(std::move(target));
    }
    return out;
}
std::vector<int> JeepLiveWorld::vehicleSupplyWeaponTypes(size_t model,size_t owner) const {
    std::vector<int> out;if(!weapons)return out;
    for(const auto* mount:weapons->supplyMounts.at(model))if(!mount->removed&&
        (owner==0||bodies[model]->graph.modelIndex.controlOwner(mount->node)==owner))out.push_back(mount->state.definition().ammoType);
    return out;
}
void JeepLiveWorld::configureSoldierInventory(const SoldierInventoryCatalog& catalog,const std::string& common){
    demand(bool(weapons),"Soldier inventory requires shared weapon catalog");
    weapons->inventoryCatalog=&catalog;
    weapons->inventory=std::make_unique<SoldierInventory>(catalog,weapons->catalog,nullptr,&weapons->effectRandom);weapons->healing=SoldierHealingParameters::load(common);
    weapons->repair=SoldierRepairParameters::load(common);
    const auto properties=terrainProperties(common);
    if(auto i=properties.find("objecttemplate.setitemcontainertype");i!=properties.end())weapons->soldierItemContainerType=std::stoi(i->second);
    weapons->inventory->observeSelection([this](int index){weapons->selection.selectItem(index);});
}
SoldierInventory* JeepLiveWorld::soldierInventory(){return weapons?weapons->inventory.get():nullptr;}
const SoldierInventory* JeepLiveWorld::soldierInventory() const{return weapons?weapons->inventory.get():nullptr;}
std::optional<ObjectSpawnerObject> JeepLiveWorld::lookupClaimedKit(size_t model) const{
    if(weapons)if(auto it=weapons->claimedMapKits.find(model);it!=weapons->claimedMapKits.end())
        return ObjectSpawnerObject{it->second->worldPosition(),{}};
    return {};
}
const WeaponSelection* JeepLiveWorld::soldierWeaponSelection() const{return weapons?&weapons->selection:nullptr;}
WeaponSelection* JeepLiveWorld::soldierWeaponSelection(){return weapons?&weapons->selection:nullptr;}
void JeepLiveWorld::filterSoldierSelectionInput(JeepLiveInput& input) {
    if(!weapons)return;
    auto& selection=weapons->selection;
    selection.enabled=weapons->inventory&&currentSoldier&&!currentSoldier->dead()&&(!driving()||personalWeaponSeat());
    // nextItem/previousItem have an infantry gate; Setup's existing-menu
    // confirmation branch is independent of that gate.
    if(selection.enabled&&weapons->inventory->usesEagleEquipment()&&(input.nextItem||input.previousItem)){
        input.seat=weapons->inventory->cycleEagleWeapon(input.nextItem);
        return;
    }
    auto routed=selection.process({input.seat,input.nextItem,input.previousItem,input.fire,input.altFire});
    input.seat=routed.number;input.fire=routed.fire;input.altFire=routed.alternate;
}
void JeepLiveWorld::chooseSoldierKit(const std::string& name){
    demand(weapons&&weapons->inventoryCatalog,"Soldier inventory is not configured");
    // addKitByName drops an existing kit; new life never deletes an earlier
    // dropped kit's weapon pool merely because another kit is constructed.
    weapons->dropKit(localPlayerOwner(),false,*weapons);
    weapons->stopHandPresentation();
    weapons->createPlayerKit(*playerOwners_.find(player.id),name);
}
void JeepLiveWorld::validateIndependentSpawnKit(const std::string& name) const {
    demand(weapons&&weapons->inventoryCatalog,"Independent spawn requires a configured Kit catalog");
    const auto found=weapons->inventoryCatalog->kits.find(canonical(name));
    demand(found!=weapons->inventoryCatalog->kits.end()&&found->second.worldGeometry,"Independent requested Kit lacks authored geometry");
    for(const auto& [slot,item]:found->second.items){(void)slot;
        demand(weapons->inventoryCatalog->items.count(item)&&weapons->catalog.weapons.count(item),"Independent requested Kit has an unsupported item");}
}
void JeepLiveWorld::createIndependentSpawnKit(SoldierPlayerOwner& owner,const std::string& name,std::optional<double> pickupTime) {
    // spawnPlayer publishes alive BEFORE creating/equipping this Kit.
    demand(weapons&&owner.bot&&owner.player.alive&&owner.soldier(),"Spawn Kit requires its assigned living player/soldier");
    auto& storage=weapons->hostedKitWorld?*weapons->hostedKitWorld:*weapons;
    storage.createPlayerKit(owner,name,[&]{
        owner.soldier()->resetDefaultAnimations();
        return owner.soldier()->lowerAnimation()?owner.soldier()->lowerAnimation()->flags():0;
    },pickupTime);
}
void JeepLiveWorld::bindHostedKitWorld(JeepLiveWorld& host){
    demand(weapons&&host.weapons&&!weapons->hostedKitWorld&&this!=&host,"Invalid hosted Kit world");
    weapons->hostedKitWorld=host.weapons.get();
    hostedCollisionWorld=&host;
}
void JeepLiveWorld::unbindHostedKitWorld(const SoldierPlayerOwners& owners){
    if(!weapons||!weapons->hostedKitWorld)return;
    auto& storage=*weapons->hostedKitWorld;
    for(auto& owner:owners.records())if(owner->hand.kitRoot){
        auto& h=owner->hand;
        suspendIndependentHand(*owner);
        for(const auto& [slot,weapon]:h.weaponOwners){(void)slot;storage.world.releaseStowedItemVehicle(weapon);storage.projectiles.releaseWeaponPool(weapon);}
        storage.removeKitRoot(*h.kitRoot);
        h.resetHeldState();
    }
    weapons->hostedKitWorld=nullptr;
    hostedCollisionWorld=nullptr;
}
void JeepLiveWorld::prepareIndependentPlayerKit(int id,const std::string& name) {
    auto* owner=playerOwners_.find(id);
    demand(weapons&&owner&&owner->bot&&owner->soldier(),"Independent kit requires its own actual soldier owner");
    demand(!owner->player.alive,"Independent kit must be initialized before the original alive publication");
    weapons->createPlayerKit(*owner,name);
}
void JeepLiveWorld::clearRoundKits(){
    if(!weapons)return;
    for(auto& [owner,kit]:weapons->droppedKits){
        kit.root->updateFlags(1);kit.root->destroyed=true;
        weapons->destroyDroppedKit(owner);
    }
}
void JeepLiveWorld::placeSoldierKit(const std::string& kit,V3 place,float heading,bool exactly){
    demand(bool(weapons),"Kits need the configured weapons");
    weapons->placeKit(kit,placementTransform(place,V3{heading,0,0}),exactly);
}
void JeepLiveWorld::dropSoldierKit(bool controlledObjectDiffers){if(weapons)weapons->dropKit(localPlayerOwner(),controlledObjectDiffers,*weapons);}
bool JeepLiveWorld::equipSoldierPack(SoldierPlayerOwner& owner,const SoldierPack& pack){
    demand(bool(weapons),"A pack needs the configured weapons");
    auto& storage=owner.bot&&weapons->hostedKitWorld?*weapons->hostedKitWorld:*weapons;return storage.equipPack(owner,pack,*weapons);
}
uint64_t JeepLiveWorld::layThing(const std::string& key,V3 place,float heading){
    demand(bool(weapons),"Things to find need the configured weapons");
    return weapons->layThing(key,placementTransform(place,V3{heading,0,0}));
}
void JeepLiveWorld::removeSoldierKit(uint64_t identity){if(weapons)weapons->removeKit(identity);}
const SoldierInventoryCatalog* JeepLiveWorld::soldierInventoryCatalog() const{return weapons?weapons->inventoryCatalog:nullptr;}
size_t JeepLiveWorld::retainedSoldierKits() const{return weapons?weapons->droppedKits.size():0;}
std::vector<SoldierDroppedKitVisual> JeepLiveWorld::droppedSoldierKits() const {
    std::vector<SoldierDroppedKitVisual> out;if(!weapons)return out;
    for(const auto& [owner,kit]:weapons->droppedKits)if(kit.root&&!(kit.root->flags&1))
        out.push_back({owner,kit.inventory->kit(),kit.root->worldTransform()});
    return out;
}
const std::vector<std::string>& JeepLiveWorld::soldierWeaponIcons() const {
    static const std::vector<std::string> empty;return weapons?weapons->weaponIcons:empty;
}
void JeepLiveWorld::setSoldierWeaponWorld(std::optional<M4> value){if(weapons)weapons->handWorld=value;}
void JeepLiveWorld::setSoldierWeaponRelative(const M4& value){
    demand(weapons&&currentSoldier&&weapons->inventory,"Soldier weapon pose lacks its actual owner");
    auto* item=weapons->inventory->selectedItem();demand(item,"Soldier weapon pose lacks its selected item");
    if(item->objectPose().initialized()){
        demand(item->objectPose().parent()==&currentSoldier->state().object,"Selected weapon belongs to another soldier generation");
        item->objectPose().setSoldierRelative(value);
    }
    weapons->handWorld=originalMatrixMultiply(value,currentSoldier->state().object.worldTransform());
}
void JeepLiveWorld::refreshSoldierWeaponVisualPose(const SoldierPlayerOwner& owner){
    if(!weapons||!owner.soldier()||owner.soldier()->dead()||owner.soldier()->removed()||!owner.hand.inventory)return;
    const auto* item=owner.hand.inventory->selectedItem();
    if(item&&item->enabled()&&item->objectPose().initialized())
        weapons->handChildren(owner.hand,*item,*owner.soldier(),VehicleWeaponEvent::Kind::MuzzlePose);
}
void JeepLiveWorld::refreshWeaponVisualPoses(){
    if(!weapons)return;
    weapons->moveMuzzles(VehicleWeaponEvent::Kind::MuzzlePose);
    for(const auto& owner:playerOwners_.records())refreshSoldierWeaponVisualPose(*owner);
}
void JeepLiveWorld::configureSoldierView(float fieldOfView){
    demand(weapons&&std::isfinite(fieldOfView)&&fieldOfView>0,"Invalid soldier render view FOV");
    weapons->zoomView.fieldOfView=fieldOfView;
}
const WeaponZoomView* JeepLiveWorld::soldierZoomView() const{return weapons?&weapons->zoomView:nullptr;}
RecoveryHudView JeepLiveWorld::soldierRecoveryHud() const {
    if(!weapons||!weapons->inventory||!currentSoldier||currentSoldier->dead()||driving())return {};
    const auto* item=weapons->inventory->selectedItem();if(!item)return {};
    // BfMenu::initHud0x420898 caches these exact template lookups. The third
    // name is deliberately LandmineProjectile, not Landmine. The bounded
    // catalog uses the same canonical template keys as its identity domain.
    const auto name=canonical(item->definition().name);
    bool special=false;
    for(const auto* wanted:{"medpack","exppack","landmineprojectile","repairpack","detonator"})
        if(name==wanted&&weapons->catalog.weapons.count(wanted)){special=true;break;}
    auto hud=currentSoldier->recoveryState().view(special);
    if(!hud.kind)if(auto heat=weapons->inventory->wornPartHeat())hud={3,*heat};
    return hud;
}
VehicleWeaponHudSample JeepLiveWorld::soldierWeaponHudSample() const {
    if(weapons)return soldierInventoryHudSample(weapons->inventory.get(),weapons->catalog);
    VehicleWeaponHudSample sample;sample.available=false;return sample;
}
void JeepLiveWorld::finishSoldierWeaponFrame(float seconds){
    if(weapons&&weapons->inventory)if(auto* item=weapons->inventory->selectedItem();item&&item->enabled()){
        if(item->definition().zoom.eagleSniper&&(driving()||!player.alive))
            item->zoom().set(false,true);
        else item->zoom().frame(seconds);
    }
}
bool JeepLiveWorld::soldierWeaponAnimationReady() const {
    auto* inventory=soldierInventory();auto* item=inventory?inventory->selectedItem():nullptr;return item&&item->animationReady();
}
std::array<float,2> JeepLiveWorld::soldierRecoilInput(unsigned pose){
    if(!weapons||!weapons->inventory)return {0,0};auto* item=weapons->inventory->selectedItem();
    if(!item)return {0,0};return weapons->recoil.sample(item->definition().poseDeviation.at(pose));
}
void JeepLiveWorld::shutdownWeapons(){weapons.reset();}
std::vector<VehicleProjectileVisual> JeepLiveWorld::projectileVisuals(bool inFlightOnly) const{return weapons?weapons->projectiles.visuals(inFlightOnly):std::vector<VehicleProjectileVisual>{};}
std::vector<VehicleProjectileEngineSound> JeepLiveWorld::projectileEngineSounds() const{
    return weapons?weapons->projectiles.engineSounds():std::vector<VehicleProjectileEngineSound>{};
}
std::vector<VehicleWeaponDummyVisual> JeepLiveWorld::weaponDummyVisuals() const{
    std::vector<VehicleWeaponDummyVisual> out;if(!weapons)return out;
    for(const auto& mount:weapons->mounts){
        if(mount->removed||bodies[mount->model]->removed()||bodies[mount->model]->destroyed(mount->node))continue;
        if(!mount->collisionDummies.empty())continue; // Drawn by the ordinary vehicle graph.
        const auto& gun=mount->state;const auto& definition=gun.definition();
        if(definition.eagleMount){
            if(!definition.visibleDummyModel.nodes.empty())for(const auto& flash:mount->eagle.flashes){
                if(ticks*91ull/75ull>=flash.end)continue;
                auto basis=modelWorld(mount->model,flash.node);
                basis.columns[3]=simd_mul(basis,simd::float4{flash.offset.x,flash.offset.y,flash.offset.z,1});
                out.push_back({mount->owner,flash.node,&definition.visibleDummyModel,basis,flash.additive});
            }
            continue;
        }
        const M4 parent=modelWorld(mount->model,mount->node);
        for(size_t index=0;index<gun.dummyVisibility().size();++index)if(gun.dummyVisibility()[index]&&!gun.dummyDisabled()[index]){
            M4 local=matrix_identity_float4x4;
            // createAllDummyProjectiles uses muzzle translation only. It
            // does not inherit projectilePosition or muzzle rotation.
            if(!definition.muzzles.empty())local.columns[3].xyz=definition.muzzles.at(index).position;
            out.push_back({mount->owner,index,&definition.visibleDummyModel,originalMatrixMultiply(local,parent)});
        }
    }
    return out;
}
void JeepLiveWorld::appendImportedBlastSprites(std::vector<ParticleSprite>& sprites,const M4& camera) const {
    if(!weapons||(weapons->eagleBlasts.empty()&&weapons->eagleSmoke.empty()&&weapons->eagleMuzzleFlares.empty()))return;
    const auto size=sprites.size();
    for(const auto& flare:weapons->eagleMuzzleFlares){
        const auto& body=*bodies[flare.model];
        if(body.removed()||body.destroyed(flare.node))continue;
        const auto center=simd_mul(modelWorld(flare.model,flare.node),simd::float4{flare.offset.x,flare.offset.y,flare.offset.z,1}).xyz;
        ce::appendQuad(sprites,camera,"ceblast_flash",center,.225f,{1,197.f/255,19.f/255,127.f/255},0,0,1,1);
    }
    for(const auto& blast:weapons->eagleBlasts)blast.append(sprites,camera,ticks*91ull/75);
    for(const auto& puff:weapons->eagleSmoke)puff.append(sprites,camera,ticks*91ull/75);
    if(size!=sprites.size())std::stable_sort(sprites.begin(),sprites.end(),
        [](const auto& a,const auto& b){return a.viewDepth>b.viewDepth;});
}
std::vector<ScoutCamera> JeepLiveWorld::scoutCameras() const{return weapons?weapons->projectiles.scoutCameras(double(ticks)/30):std::vector<ScoutCamera>{};}
std::optional<V3> JeepLiveWorld::tracedProjectilePosition(uint64_t id)const{return weapons?weapons->projectiles.objectPosition(id):std::nullopt;}
std::optional<int> JeepLiveWorld::weaponAmmo(size_t model,const std::string& name) const{
    if(weapons)for(const auto& m:weapons->mounts)if(m->model==model&&m->state.definition().name==canonical(name))return m->state.ammo();return {};
}
std::optional<float> JeepLiveWorld::weaponHudDeviation() const {
    return originalMountedCrosshairDeviation(weaponHudSamples());
}
std::vector<VehicleWeaponHudSample> JeepLiveWorld::weaponHudSamples() const {
    const auto model=drivenModel(),control=occupiedControlNode();
    if(!weapons||!model||!control)return {};
    const auto& graph=bodies[*model]->graph;
    std::vector<VehicleWeaponHudSample> samples;
    forEachMountedWeapon(graph,*control,[&](size_t node,const std::string& type){
        if(type!="firearms")return;
        bool found=false;
        for(const auto& mount:weapons->mounts)if(mount->model==*model&&mount->node==node&&!mount->removed){
            const auto& state=mount->state;const auto& definition=state.definition();VehicleWeaponHudSample sample;
            sample.templateName=definition.name;
            sample.readMagazines(state.magazineAmmo(),definition.magazineSize,definition.magazines);
            sample.reloadRemaining=state.reloadRemaining();sample.fireRemaining=state.fireRemaining();
            sample.reloadTime=definition.reloadTime;sample.firePeriod=1.f/definition.roundsPerSecond;
            sample.heat=state.heat();sample.deviation=state.deviation();samples.push_back(std::move(sample));found=true;break;
        }
        if(!found){VehicleWeaponHudSample sample;sample.templateName=graph.model.nodes[node].name;sample.available=false;samples.push_back(std::move(sample));}
    });
    return samples;
}
size_t JeepLiveWorld::weaponShots() const{return weapons?weapons->shots:0;}
size_t JeepLiveWorld::projectileImpacts() const{return weapons?weapons->impacts:0;}
void JeepLiveWorld::configureRepairUser(RepairUser& user,const SoldierInventory* inventory) {
    if(!weapons)return;
    const auto identity=[this](const std::string& name)->std::optional<uint64_t> {
        auto found=weapons->catalog.projectiles.find(canonical(name));
        if(found==weapons->catalog.projectiles.end())return {};
        return reinterpret_cast<uintptr_t>(&found->second);
    };
    // BFSoldierTemplate::init caches these named template lookups. Definition
    // addresses stand for those immutable identities in the bounded catalog.
    user.explosiveTemplateIdentity=identity("ExpPackProjectile");
    user.mineTemplateIdentity=identity("LandmineProjectile");
    user.item=[inventory,identity](unsigned slot)->std::optional<RepairInventoryItem> {
        if(!inventory)return {};
        auto found=inventory->items().find(int(slot));
        if(found==inventory->items().end())return {};
        auto* item=found->second.get();RepairInventoryItem out;
        out.handFireArmsTemplate=true;
        out.projectileTemplateIdentity=identity(item->firearms().definition().projectile);
        out.reloadAmmo=[item](unsigned amount) {
            // The admitted mine/pack definitions have autoReload disabled.
            // Any replacement requiring parent message9 remains explicit
            // until that parent dispatch is supplied.
            item->firearms().reloadAmmo(amount);
        };
        return out;
    };
}
void JeepLiveWorld::describeRepairProjectile(RepairTarget& target,ObjectNode& root) {
    if(!weapons)return;
    auto projectile=weapons->projectiles.projectileForRoot(root);if(!projectile)return;
    target.templateIdentity=reinterpret_cast<uintptr_t>(projectile->definition);
    const uint64_t identity=projectile->identity;
    // Reset is synchronous, while pool slots and the descriptor vector remain
    // allocated; its deferred message cancellation cannot invalidate either.
    target.resetProjectile=[this,identity]{weapons->projectiles.resetProjectile(identity);};
}
void JeepLiveWorld::weaponInput(const JeepLiveInput& input){if(weapons)weapons->input(input);}
void JeepLiveWorld::deferObjectRemoval(uint64_t owner,std::function<void()> callback){
    demand(bool(callback),"Object removal requires its destructor callback");
    if(weapons)weapons->projectiles.deferObjectDestruction(owner,std::move(callback));
    else pendingObjectRemoval.push_back(std::move(callback));
}
void JeepLiveWorld::weaponUpdate(){
    if(weapons){weapons->update();return;}
    updateStaticSupplies();
    // ObjectManager0x1a4f34 drains a swapped batch, then destructors' newly
    // queued removals, even when this world has no FireArms instances.
    while(!pendingObjectRemoval.empty()){
        auto batch=std::move(pendingObjectRemoval);pendingObjectRemoval.clear();
        for(auto& callback:batch)callback();
    }
}
void JeepLiveWorld::weaponUpdateLocalPlayer(){if(weapons)weapons->updateLocalHand();}
void JeepLiveWorld::weaponUpdateWorld(){
    if(weapons){weapons->retireRemovedVehicles();weapons->updateWorld();return;}
    weaponUpdate();
}
void JeepLiveWorld::dropIndependentPlayerKit(SoldierPlayerOwner& owner){
    if(!weapons)return;
    auto& storage=weapons->hostedKitWorld?*weapons->hostedKitWorld:*weapons;
    // The shared world owns the dropped Kit. Its previous holder's world owns the active muzzle and audio handles.
    storage.dropKit(owner,owner.soldier()&&owner.controlledObject()!=&owner.soldier()->state().object,*weapons);
}
void JeepLiveWorld::suspendIndependentHand(SoldierPlayerOwner& owner){
    if(!weapons||!owner.hand.world)return;
    weapons->stopIndependentHand(owner);
    owner.hand.world.reset();
    owner.hand.wasActive=false;
}
void JeepLiveWorld::prepareIndependentWeaponInput(SoldierPlayerOwner& owner,SoldierPreviewInput& input,double gameTime){
    auto& h=owner.hand;auto& soldier=*owner.soldier();
    demand(h.inventory&&h.inventory->selectedItem(),"Independent controlled soldier lacks actual equipment");
    prepareWornEquipment(*h.inventory,soldier,input);
    auto* item=h.inventory->selectedItem();
    weapons->presentIndependentHandItem(owner);
    if(!item->enabled())item->enable(gameTime);h.wasActive=true;
    soldier.setItemReady(item->ready());input.fire=input.fire&&item->animationReady()&&weapons->modShotAllowed(owner,item,item->firearms().definition(),ModWeaponStation::Hand);
    input.alternateFire=input.alternateFire&&item->alternateAnimationReady();
    const auto recoil=h.recoil.sample(item->definition().poseDeviation.at(soldier.pose()));input.recoilX=recoil[0];input.recoilY=recoil[1];
    if(item->definition().changeWeaponWhenEmpty&&item->firearms().totalAmmo()==0){
        h.inventory->selectBestLoaded(soldier.lowerAnimation()->flags(),gameTime,h.recoil.remaining);
        weapons->presentIndependentHandItem(owner);
    }
    soldier.observeHandWeaponInput([stable=&owner,raw=input](unsigned pose,bool jump){
        if(stable->hand.inventory)if(auto* selected=stable->hand.inventory->selectedItem())
            selected->updateDeviation({raw.forward,raw.strafe,raw.mouseX,raw.mouseY,pose,jump});
    });
}
void JeepLiveWorld::fireIndependentHand(SoldierPlayerOwner& owner,bool pressed,std::optional<uint32_t> actionIndex){
    auto& actor=*owner.soldier();
    auto& hand=owner.hand;
    if(actionIndex)hand.actionIndex=actionIndex;
    auto* item=hand.inventory->selectedItem();
    if(actor.dead()||(actor.lowerAnimation()->flags()&2)||!item||!item->enabled())return;
    if(pressed)actor.recoveryState().beginMessage();
    auto& state=item->firearms();
    if(pressed){
        auto& host=weapons->hostedKitWorld?*weapons->hostedKitWorld:*weapons;
        const auto rule=host.lockRules(state.definition().projectile,ModWeaponStation::Hand);
        if(rule&&rule->requireScope&&item->definition().zoom.useScope&&item->zoom().savedFieldOfView()<=0)
            item->alternateFire(true,true,nullptr);
        pressed=host.modShotAllowed(owner,item,state.definition(),ModWeaponStation::Hand);
    }
    const auto held=item->objectPose().worldTransform();
    hand.world=held;
    auto& sound=*hand.sounds.at(hand.inventory->selectedIndex());
    const auto before=state.fireSerial();
    const float fire=state.fireRemaining(),heat=state.overheatRemaining();
    if(state.definition().magazineType==1){
        if(pressed&&weapons->usePrimaryPack(actor,*item,owner.player,*hand.inventory)){
            if(state.ammo()>0)weapons->sounds(sound.observeInput(true,fire,heat,true,hand.presentationOwner,held));
            item->consumeResource();
        }
    }else{
        if(pressed){
            auto context=weapons->independentHandContext(owner);
            auto& scene=hostedCollisionWorld?*hostedCollisionWorld:*this;
            item->fire(true,!scene.placementObstructed(state.definition(),actor),held,actor.state().physics.velocity,-14.729999542236328f,30,&context);
        }
        weapons->sounds(sound.observeInput(pressed&&state.reloadRemaining()<=0,fire,heat,state.fireSerial()!=before,hand.presentationOwner,held));
    }
    if(owner.aiInput.test(23)){
        auto& host=weapons->hostedKitWorld?*weapons->hostedKitWorld:*weapons;
        host.alternateHand(owner);
    }
}
void JeepLiveWorld::pickupIndependentItem(SoldierPlayerOwner& owner,float reach){
    auto& storage=weapons->hostedKitWorld?*weapons->hostedKitWorld:*weapons;
    storage.pickupKit(owner,*weapons,reach);
}
void JeepLiveWorld::reloadIndependentHand(SoldierPlayerOwner& owner){
    auto* item=owner.hand.inventory->selectedItem();
    std::optional<M4> pose;
    if(item&&item->objectPose().initialized())pose=item->objectPose().worldTransform();
    weapons->reloadSoldierHand(*owner.soldier(),owner.hand,false,pose);
}
void JeepLiveWorld::updateIndependentWeaponNormal(SoldierPlayerOwner& owner){
    if(!owner.hand.inventory)return;
    VehicleWeaponUpdateCallbacks callbacks;
    callbacks.fire=[this,&owner](bool released){weapons->updateIndependentHandFire(owner,released);};
    callbacks.forwardReloadMessage=[this,&owner]{reloadIndependentHand(owner);};
    callbacks.selectBestLoadedWeapon=[this,&owner]{
        auto& actor=*owner.soldier();if(actor.dead())return;
        const uint32_t lower=actor.lowerAnimation()?actor.lowerAnimation()->flags():0;
        owner.hand.inventory->selectBestLoaded(lower,weapons->simulationTime(),owner.hand.recoil.remaining);
        weapons->presentIndependentHandItem(owner);
    };
    auto pose=[&]()->std::optional<M4>{
        const auto* item=owner.hand.inventory->selectedItem();
        return item&&item->objectPose().initialized()?std::optional<M4>(item->objectPose().worldTransform()):std::nullopt;
    };
    owner.hand.inventory->update(1.f/30,30,[&]{weapons->ejectHandClip(*owner.soldier(),owner.hand,pose());},&callbacks);
    auto* item=owner.hand.inventory->selectedItem();
    if(item&&owner.hand.wasActive&&owner.hand.world){
        auto& h=owner.hand;
        weapons->sounds(h.sounds.at(h.inventory->selectedIndex())->update(1.f/30,30,item->firearms().ammo(),h.presentationOwner,*h.world));
        VehicleWeaponEvent move;move.kind=VehicleWeaponEvent::Kind::WeaponSoundMove;move.owner=h.presentationOwner;move.world=*h.world;
        weapons->emit(move);
        weapons->handChildren(h,*item,*owner.soldier(),VehicleWeaponEvent::Kind::MuzzleMove);
    }
}
void JeepLiveWorld::prepareWornEquipment(SoldierInventory& equipment,SoldierPreview& soldier,SoldierPreviewInput& input){
    if(!equipment.hasActiveParts())return;
    auto& scene=hostedCollisionWorld?*hostedCollisionWorld:*this;
    auto actions=input.equipmentActions;
    if(input.jump)actions|=uint64_t{1}<<9;
    const uint32_t flags=soldier.lowerAnimation()?soldier.lowerAnimation()->flags():0;
    input.equipmentAcceleration=equipment.updateActiveParts(actions,flags,[&]{
        auto& root=soldier.state().object;
        const auto start=root.worldPosition();const V3 up{0,5,0};
        GridSegmentResults hits;
        scene.scenery.pointSegmentQuad(start,up,hits);scene.collisions.pointSegmentQuad(start,up,hits,VerticalSegmentCells::All);
        scene.scenery.pointSegmentBinary(start,up,hits);scene.collisions.pointSegmentBinary(start,up,hits);
        sortGridSegmentResults(hits,placementQuerySort);CollisionTraversalContext context;
        return !originalRootObjectIntersection(start,up,hits,context,[&](ObjectNode& node){return &node.root()!=&root;});
    },input.overrideAirMovement);
}
void JeepLiveWorld::prepareSoldierWeaponInput(SoldierPreviewInput& input,bool fire,bool alternateFire){
    if(!weapons||!weapons->inventory||!currentSoldier)return;
    prepareWornEquipment(*weapons->inventory,*currentSoldier,input);
    auto* item=weapons->inventory->selectedItem();
    currentSoldier->setItemReady(item&&item->ready());
    input.fire=fire&&item&&item->animationReady()&&weapons->modShotAllowed(localPlayerOwner(),item,item->firearms().definition(),ModWeaponStation::Hand);
    // BFSoldier0xd7b4c..d7b70 retains alternate channel23 only while the
    // original alternate-animation predicate is true. Raw message7 has
    // already reached the weapon before ordinary update, independently.
    input.alternateFire=alternateFire&&item&&item->alternateAnimationReady();
    auto recoil=soldierRecoilInput(currentSoldier->pose());input.recoilX=recoil[0];input.recoilY=recoil[1];
    // d7bd0..d7c00, after recoil: final-ammo selection is an input phase
    // operation, separate from the hide-expiry callback in FireArms update.
    if(item&&item->definition().changeWeaponWhenEmpty&&item->firearms().totalAmmo()==0)
        weapons->selectBestHandItem();
    const auto raw=input;
    currentSoldier->observeHandWeaponInput([this,raw](unsigned pose,bool jumpingWithoutLadder){
        if(!weapons||!weapons->inventory)return;
        auto* weapon=weapons->inventory->selectedItem();if(!weapon)return;
        // d90a8..d9150: cached original input axes, post-transition pose,
        // and filtered action with no ladder target, before physics.
        weapon->updateDeviation({raw.forward,raw.strafe,raw.mouseX,raw.mouseY,pose,jumpingWithoutLadder});
    });
}

void JeepLiveWorld::eagleHullDestroyed(size_t model){
    const auto hull=vehicleCatalog.importedHulls.find(canonical(modelDefinition(model).name));
    if(hull==vehicleCatalog.importedHulls.end())return;
    auto& body=dynamics(model);
    const auto position=body.graph.nodes.front()->object.worldPosition();
    // The original water death bypasses the ordinary wreck noise and debris.
    if(auto* mobile=dynamic_cast<PassiveVehiclePhysics*>(&body);mobile&&mobile->sankInEagleWater()){
        if(eagleHullSound)eagleHullSound(model,16,position);
        if(!weapons)return;
        auto& particles=weapons->eagleSmoke;
        const auto now=eagleWorldTick();
        const float force=std::clamp(simd_length(body.body.linear.velocity)*(.05f/3.64f),.15f,.6f);
        const int count=force<.3f?int(20*(force+.7f)):20;
        // 46a050 returns the next unsigned 16-bit sample. Draw once per source parameter.
        auto next=[&](){return uint16_t(weapons->effectRandom.uniform()*65535.f);};
        for(int i=0;i<count;++i){
            const unsigned life=unsigned(((next()&31)*.005+force+.75)*36.4);
            const float dz=(int(next()%6)-3)*force*.8f;
            const float dy=(6+int(next()%5))*force;
            const float dx=(int(next()%6)-3)*force*.8f;
            particles.push_back({now,now,position,V3{dx,dy,dz},ce::RocketSmoke::Kind::WaterSpray,
                                 .5f,(force+.75f)*.75f,1.02f,life});
        }
        if(!vehicleCatalog.eagleWaterMarks)return;
        for(int i=0;i<2;++i){
            const float dx=(int(next()&7)-4)*.1f;
            const float dz=(int(next()&7)-4)*.1f;
            particles.push_back({now,now,position+V3{dx,.2f,dz},{},ce::RocketSmoke::Kind::WaterMark,1,
                                 (10+i*force*3)*.1f,1.03f,72});
        }
        return;
    }
    if(eagleHullSound)eagleHullSound(model,9,position);
    if(!hull->second.breakApart||!weapons)return;
    auto* listener=localPlayerOwner().soldier();
    if(!listener)return;
    const auto delta=playerCamera(*listener).columns[3].xyz-position;
    const float distance=simd_length(delta);
    if(distance>250.f)return;
    weapons->eagleBlasts.push_back({ticks*91ull/75,position,position+(distance>0?delta*(4.f/distance):V3{}),true});
}

void JeepLiveWorld::projectileIntegrate(){
    if(!weapons)return;
    weapons->projectiles.integrate();
    auto& smoke=weapons->eagleSmoke;
    const uint64_t now=(ticks+1ull)*91/75;
    auto& blasts=weapons->eagleBlasts;
    blasts.erase(std::remove_if(blasts.begin(),blasts.end(),[&](const auto& b){return now-b.start>=b.duration();}),blasts.end());
    if(!eagleDamageEmitters.empty()){
        auto* soldier=localPlayerOwner().soldier();
        if(soldier){
            const V3 listener=playerCamera(*soldier).columns[3].xyz;
            const auto driven=drivenModel();
            for(const auto& [model,profile]:eagleDamageEmitters){
                const auto& body=dynamics(model);
                const auto* hull=body.armorFor(0);
                if(!hull||hull->destroyed||body.removed()||hull->maxHitpoints<=0)continue;
                const float damage=1.f-hull->hitpoints/hull->maxHitpoints;
                if(damage<=.2f)continue;
                const auto pose=modelWorld(model,0);
                if(simd_distance_squared(listener,pose.columns[3].xyz)>250.f*250.f)continue;
                using Kind=ce::RocketSmoke::Kind;
                const Kind kind=damage<.5f?Kind::HullHaze:damage<.8f?Kind::HullSmoke:Kind::HullFire;
                const float alpha=damage<.5f?(damage-.2f)*(4.f/3.f):damage<.8f?damage+.1f:.15f+.75f*(damage-.8f);
                for(uint64_t tick=eagleWorldTick()+1;tick<=now;++tick){
                    for(const auto& outlet:profile->outlets){
                        if(outlet.large?((tick&1)==0||tick%3!=0):((tick&2)==0))continue;
                        if(!outlet.large&&driven==model&&vehicleCameraMode()==VehicleCameraMode::Cockpit)continue;
                        const V3 p=simd_mul(pose,simd::float4{outlet.offset.x,outlet.offset.y,outlet.offset.z,1}).xyz;
                        const V3 v=body.body.linear.velocity*(.75f/3.64f);
                        smoke.push_back({tick,tick,p,v,kind,alpha,outlet.radius,outlet.growth,outlet.life});
                    }
                }
            }
        }
    }
    auto& flares=weapons->eagleMuzzleFlares;
    flares.erase(std::remove_if(flares.begin(),flares.end(),[&](const auto& f){return now>=f.expires;}),flares.end());
    for(auto it=weapons->eagleBurns.begin();it!=weapons->eagleBurns.end();){
        const auto* owner=damagePlayer(it->first);
        auto* person=owner?owner->soldier():nullptr;
        auto& burn=it->second;
        if(person!=burn.soldier||!person||person->worldGridObjectId()!=burn.life||person->dead()||
           person->removed()||now>burn.expires){
            it=weapons->eagleBurns.erase(it);
            continue;
        }
        for(;burn.next<=now;++burn.next)if(!(burn.next&7)&&!person->dead())
            damageSoldier(*person,1.f,person->state().object.worldPosition(),burn.source);
        ++it;
    }
    if(smoke.empty())return;
    std::vector<ce::RocketSmoke> after;
    smoke.erase(std::remove_if(smoke.begin(),smoke.end(),[&](auto& p){
        p.advance(now);
        if(now<p.start||now-p.start<p.duration())return false;
        // Only the odd tick's visible Fire projectile schedules BSmoke.
        if(p.flame()&&(p.start&1))
            after.push_back({p.start+p.duration(),p.start+p.duration(),p.center,p.speed*.5f,ce::RocketSmoke::Kind::AfterSmoke});
        return true;
    }),smoke.end());
    smoke.insert(smoke.end(),after.begin(),after.end());
}
void JeepLiveWorld::projectileGatherPoints(){if(weapons)weapons->projectiles.gatherPoints();}
std::vector<VehicleDynamics*> JeepLiveWorld::dynamicResponseBodies()const{
    auto active=weapons?weapons->projectiles.activeResponseBodies():std::vector<VehicleDynamics*>{};
    if(auto emitted=emittedObjects.lock())for(auto* body:emitted->responseBodies())active.push_back(body);
    std::vector<VehicleDynamics*> ordered;ordered.reserve(active.size());
    for(auto* body:collisions.registeredBodies())if(std::find(active.begin(),active.end(),body)!=active.end())ordered.push_back(body);
    demand(ordered.size()==active.size(),"Dynamic response root lost its shared registration");return ordered;
}
void JeepLiveWorld::projectileGatherBodies(){for(auto* body:dynamicResponseBodies()){
    scenery.beginVehicle();collisions.beginVehicle(*body);body->gatherWorld();
}}
void JeepLiveWorld::projectileSolvePoints(){if(weapons)weapons->projectiles.solvePoints();}
void JeepLiveWorld::projectileSolveBodies(){for(auto* body:dynamicResponseBodies())body->solveWorld();}
void JeepLiveWorld::projectileFinish(){
    if(weapons){weapons->projectiles.finishFrame();weapons->moveMuzzles();}
    if(auto emitted=emittedObjects.lock())emitted->finishFrame();
}
}
