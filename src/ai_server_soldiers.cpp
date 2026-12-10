// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_server_soldiers.hpp"
#include "game_profile.hpp"
#include "ai_infantry_encounter_sight.hpp"
#include "ai_object_declarations.hpp"
#include "ai_projectile_perception.hpp"
#include "ai_virtual_fire.hpp"
#include "ai_server_playing.hpp"
#include "ai_server_infantry_frame.hpp"
#include "projectile_damage.hpp"
#include "ai_server_spawn_selection.hpp"
#include "player_manager.hpp"
#include "camera_shake.hpp"
#include <set>
namespace bf {
namespace {
inline std::vector<std::string> spawnKitNames(const SoldierSpawnCatalog& spawns){
    std::vector<std::string> names;
    for(const auto& kit:spawns.kits)names.push_back(kit.second);
    return names;
}
VehicleWeaponCatalog serverWeapons(Vfs& assets,const SoldierInventoryCatalog& inventory,const VehicleModels* placed,SceneAiHierarchies& hierarchy){
    auto projection=inventory.weaponProjection();
    if(!placed)return VehicleWeaponCatalog::load(assets,projection,{},&hierarchy);
    VehicleModel mounted;
    auto includeGuns=[&](const VehicleModel& vehicle){
        for(const auto& node:vehicle.nodes)if(node.type=="firearms")mounted.nodes.push_back(node);
    };
    for(const auto& vehicle:placed->vehicles)includeGuns(vehicle);
    for(const auto& entry:placed->spawnTemplates)includeGuns(entry.second);
    for(const auto& entry:placed->weaponTargets)includeGuns(entry.second);
    projection.weaponTargets=placed->weaponTargets;
    projection.vehicles.push_back(std::move(mounted));
    auto shakes=CameraShakeDefinitions::forVehicles(assets,projection);
    return VehicleWeaponCatalog::load(assets,projection,[&](const auto& name){return shakes.find(name)!=nullptr;},&hierarchy);
}

}
AiServerSoldiers::AiServerSoldiers(Vfs& assets,const Terrain& terrain,const SoldierSpawnCatalog& spawns,
            SoldierPlayerOwners& players,ObjectIdentityRegistry& ids,AiKitRegistry& aiKits,
            AiLiveInformationWorld& live,const AiPathfindingSetup& path,ParticleRandom& random,
            const std::function<uint32_t()>& word,AiServerSoldierWorldSources services,const VehicleModels* placedModels)
        :assets_(assets),players_(players),scene_(Scene::load(assets,terrain.prefix,&terrain)),
        contacts_(loadContactMaterials(assets,bf::gamePath("game/materialmanagerdefine.con"))),damage_(DamageMaterials::load(assets)),
        inventory_(SoldierInventoryCatalog::load(assets,spawnKitNames(spawns))),
        weapons_(serverWeapons(assets,inventory_,placedModels,scene_.aiHierarchy)),
        kits_(inventoryWorldModels_,terrain,scene_,contacts_.materials,&damage_),
        hand_(templates_,weaponTemplates_,[this](const VehicleWeaponDefinition& w){return kits_.initializeAiWeaponProjectile(w,time_());},services.time),
        time_(services.time),path_(path),actors(assets,terrain,scene_,contacts_.materials,damage_,ids),
        soldiers(live,templates_,path,aiKits,hand_,std::move(services)){
    declarationIssues_=loadAiObjectDeclarations(assets,templates_,&weaponTemplates_);
    actors.mountedPose=[this](int id,SoldierPreview& soldier,SoldierBodyPose& body,MountedSoldierIkBindings::Phase phase){
        auto* owner=players_.find(id);
        if(!owner||owner->soldier()!=&soldier||!owner->controlledObject())return;
        auto* vehicleOwner=vehicle(*owner->controlledObject());if(!vehicleOwner)return;
        const auto& graph=vehicleOwner->graph();
        auto& actor=soldier.state().object;
        const auto attachment=graph.findIndex(*actor.parent);
        if(!attachment)return;
        auto entry=mountedBindings_.try_emplace(&graph,graph.model,weapons_).first;
        entry->second.update([&](const auto& bone,const auto& target){return body.applyIk(bone,target);},
            graph.index(*owner->controlledObject()),*attachment,phase,actor.worldTransform(),
            [&](size_t n){return graph.nodes[n]->object.worldTransform();},
            [&](size_t n){
                for(auto* part=&graph.nodes[n]->object;part;part=part->parent)if(part->flags&1)return false;
                return true;
            });
    };
    kits_.configureWeapons(weapons_,word,time_,&random,&ids);
    kits_.configureSoldierInventory(inventory_,assets.text("objects/soldiers/common/commonsoldierdata.inc"));
    kits_.soldierItemCreated=[this](HandWeaponState& item){return bool(hand_.initialize(item));};
    kits_.soldierItemRemoving=[this](HandWeaponState& item){hand_.remove(item);};
    kits_.soldierKitChanged=[this](SoldierPlayerOwner& owner,bool attached){
        auto& root=owner.soldier()->state().object;
        if(!soldiers.primary().identity(root))return;
        soldiers.primary().updateObject(root);
        if(attached)soldiers.initializeKit(root,originalAiKitType(owner.hand.inventory->kit()->type));
    };
}
std::unique_ptr<SoldierPreview> AiServerSoldiers::create(const IndependentSoldierSpawn& request){
    auto* owner=players_.find(request.playerId);
    demand(owner && owner->player.team==request.team,"Server actor lost its original BFPlayer");
    auto actor=actors.create(request);
    kits_.bindSoldierDamageFeedback(*actor);
    try{soldiers.initialize(*owner,*actor,actors.definition(*actor));}
    catch(...){actors.remove(*actor);throw;}
    return actor;
}
void AiServerSoldiers::equip(SoldierPlayerOwner& owner,const std::string& name){kits_.createIndependentSpawnKit(owner,name,time_());}
AiServerVehiclePositions& AiServerSoldiers::initializeVehicle(AiServerPlacedSpawnWorld& placed,VehicleCollisionGraph& graph){
    auto* vehicle=initializeVehicleIfPresent(placed,graph);
    demand(vehicle,"Expected an authored AI component on this vehicle");
    return *vehicle;
}
AiServerVehiclePositions* AiServerSoldiers::initializeVehicleIfPresent(AiServerPlacedSpawnWorld& placed,VehicleCollisionGraph& graph){
    demand(!graph.nodes.empty()&&!vehicle(graph.nodes.front()->object),"Missing or already registered vehicle root");
    auto topology=std::make_unique<AiRealPositions>(graph);
    topology->bindVehicleDeclarations(templates_,weaponTemplates_);
    if(topology->size()==0)return nullptr;
    auto& positions=*topology;
    auto owner=std::make_unique<AiServerVehiclePositions>(placed,positions,soldiers.information());
    auto* record=owner.get();
    // Shared children publish a Real record to the neutral grid during init. Its radius
    // getter must already see this specific child and the Physical provider being built.
    try{
        for(const auto& node:graph.nodes)if(positions.find(node->object))
            demand(vehicleObjects_.emplace(&node->object,record).second,"Duplicate vehicle AI component identity");
        owner->initialize(assets_,vehicleTemplates_,path_,soldiers.sources(),weaponTemplates_,weapons_,
            [this](const auto& gun){return kits_.initializeAiWeaponProjectile(gun,time_());});
        owner->bindKnowledge(soldiers.knowledge().world());
        topologies_.push_back(std::move(topology));
        vehicles_.push_back(std::move(owner));
    }catch(...){
        owner.reset(); // Remove current grid generations while the component mapping still exists.
        for(const auto& node:graph.nodes){
            auto i=vehicleObjects_.find(&node->object);
            if(i!=vehicleObjects_.end()&&i->second==record)vehicleObjects_.erase(i);
        }
        if(!topology)topologies_.pop_back();
        throw;
    }
    return record;
}
void AiServerSoldiers::removeVehicle(VehicleCollisionGraph& graph){
    mountedBindings_.erase(&graph);
    auto* owner=vehicle(graph.nodes.front()->object);
    if(!owner)return;
    auto i=std::find_if(vehicles_.begin(),vehicles_.end(),[owner](const auto& v){return v.get()==owner;});
    const auto index=std::distance(vehicles_.begin(),i);
    // The Real/Known removal hooks still need the identity and component map.
    vehicles_.erase(i);
    for(const auto& node:graph.nodes)vehicleObjects_.erase(&node->object);
    topologies_.erase(topologies_.begin()+index);
}
AiServerVehiclePositions* AiServerSoldiers::vehicle(ObjectNode& object)const{
    auto i=vehicleObjects_.find(&object);return i==vehicleObjects_.end()?nullptr:i->second;
}
std::unique_ptr<AiInfantryEncounterSight> AiServerSoldiers::makeSight(Vfs& assets,const Terrain& terrain,AiServerPlacedSpawnWorld& placed,
        AiBotObjectMap& map,AiBotRuntime& runtime,std::function<float()> random,const std::vector<AiServerVehicleSight::Registration>* ordered){
    auto sight=std::make_unique<AiInfantryEncounterSight>(assets,terrain,scene_,std::move(random),&templates_);
    sight->bindActors(players_,actors,soldiers.information(),soldiers.primary(),soldiers.knowledge(),map,runtime,time_);
    sight->bindPlacedVehicles(placed,[this](ObjectNode& o){return vehicle(o);},ordered);
    return sight;
}
void AiServerSoldiers::registerStaticCover(AiInfantryEncounterSight& sight){
    auto* grids=soldiers.sources().grids();demand(grids,"Static Cover requires the initialized level grids");
    sight.configureCovers(scene_.aiHierarchy,soldiers.information(),*grids,time_);
}
AiServerSoldiers::~AiServerSoldiers(){
    if(localProjectileWorld_){
        localProjectileWorld_->weaponProjectiles().controlledObjectForPlayer=std::move(priorLocalProjectileControl_);
        localProjectileWorld_->weaponProjectiles().aiFired={};
        localProjectileWorld_->weaponProjectiles().aiTimeout={};
        localProjectileWorld_->aiProjectileImpact={};
    }
    auto& projectiles=kits_.weaponProjectiles();
    projectiles.aiFired={};projectiles.aiTimeout={};kits_.aiProjectileImpact={};
    projectiles.controlledObjectForPlayer={};
    vehicles_.clear();vehicleObjects_.clear();
    soldiers.primary().clear();
    for(auto& owner:players_.records())if(owner->soldier() && actors.owns(*owner->soldier())){
        owner->hand.resetHeldState();
        actors.remove(*owner->soldier());
    }
    // Dropped Kits belong to kits_ and their item destructors run after
    // hand_ would be destroyed. End the binding while both worlds are live.
    kits_.soldierItemCreated={};kits_.soldierItemRemoving={};kits_.soldierKitChanged={};
    hand_.clear();
}

void AiServerSoldiers::bindProjectileEvents(std::vector<AiRegisteredBot*> roster,AiMainConstruction& main,std::function<float()> uniform,JeepLiveWorld* local){
    auto& slots=main.collision().projectiles();
    auto& projectiles=kits_.weaponProjectiles();
    demand(!projectiles.aiFired&&!projectiles.aiTimeout&&!kits_.aiProjectileImpact,"Hosted projectile feedback already bound");
    projectiles.controlledObjectForPlayer=[this](int id)->ObjectNode*{
        auto* owner=players_.find(id);return owner?owner->controlledObject():nullptr;};
    auto registeredShooter=[roster](const VehicleProjectileWorld::ProjectileObject& shot)->AiBotMainOwner*{
        if(shot.firingPlayer)for(auto* record:roster)if(record->bot().player().getId()==*shot.firingPlayer)
            return &record->bot();
        return nullptr;
    };
    auto shooter=[registeredShooter](const auto& shot)->AiBotMainOwner*{
        auto* bot=registeredShooter(shot);
        return bot&&bot->player().getIsAlive()?bot:nullptr;
    };
    // handleProjectileTimeout 0x712458 uses the player-ID registration and
    // BotMain::isDeactivated (+5d). A dead soldier still owns in-flight shots.
    projectiles.aiTimeout=[registeredShooter,&slots](const auto& shot){
        if(auto* bot=registeredShooter(shot);bot&&!bot->lifecycle.forcedDead)
            originalAiShotTimeout(bot->fireCorrection,slots,bot->id(),shot.objectId.value());
    };
    auto information=[this](ObjectNode& node,int side){
        if(auto* v=vehicle(node))return v->informationForSide(node,side);
        return soldiers.primary().identity(node)?soldiers.knowledge().world().getInformation(node,side):UINT32_MAX;
    };
    AiProjectileObserverUnit unit=[this,information](ObjectNode& node,int side)->std::optional<AiProjectileObservedUnit>{
        const uint32_t h=information(node,side);if(h==UINT32_MAX)return {};
        auto* v=vehicle(node);
        if(auto* real=soldiers.information().lookup(h)){
            soldiers.information().updateInformationTime(node,float(time_()));
            if(real->flags&8u)return AiProjectileObservedUnit{h,v?v->unit(node).information(h).battle:soldiers.primary().unit(node).information(h).battle};
        }else if(auto* known=soldiers.knowledge().world().lookup(h)){
            soldiers.knowledge().world().setTime(h,time_());
            if(known->flags()&8u)return AiProjectileObservedUnit{h,v?v->knownUnit(h).battle:soldiers.knowledge().unit(h).state().battle};
        }
        return {};
    };
    auto notify=[this,roster,unit](AiFireObservation kind,V3 point,
            SoldierPlayerOwner& owner,ObjectNode* source,ObjectNode* target){
        for(auto* record:roster){
            auto& listener=record->lifecycle().player();auto* controlled=listener.controlledObject();
            if(kind==AiFireObservation::DirectHit&&(!controlled||!target||&controlled->root()!=&target->root()))continue;
            originalAiObserveProjectile(record->bot().incomingFire,listener,owner,kind,point,
                controlled,source,unit,time_);
        }
    };
    if(local){
        auto& shots=local->weaponProjectiles();
        // Infantry kits simulate their rounds in a separate owner. The hosted
        // mod and running engines belong to this same live match.
        if(shots.modProjectileProfile){
            projectiles.modProjectileProfile=shots.modProjectileProfile;
            projectiles.modDirectHitFraction=shots.modDirectHitFraction;
            projectiles.modRunningEngines=shots.modRunningEngines;
            projectiles.bindModLaunch=shots.bindModLaunch;
        }
        demand(!shots.aiFired&&!shots.aiTimeout&&!local->aiProjectileImpact,"Listen-server projectile observer already bound");
        auto localEvent=[local,notify](AiFireObservation kind,const auto& shot,ObjectNode* hit=nullptr){
            auto& player=local->localPlayerOwner();
            if(shot.firingPlayer==player.player.id)
                notify(kind,shot.object->worldPosition(),player,local->playerControlledObject(player.player.id),hit);
        };
        localProjectileWorld_=local;
        priorLocalProjectileControl_=std::move(shots.controlledObjectForPlayer);
        shots.controlledObjectForPlayer=[this,local](int id)->ObjectNode*{
            if(id!=local->localPlayerOwner().player.id)if(auto* owner=players_.find(id))return owner->controlledObject();
            return priorLocalProjectileControl_?priorLocalProjectileControl_(id):nullptr;
        };
        shots.aiFired=[localEvent,shooter,&projectiles](const auto& shot){
            if(shooter(shot))projectiles.aiFired(shot);
            else localEvent(AiFireObservation::Shot,shot);
        };
        shots.aiTimeout=projectiles.aiTimeout;
        local->aiProjectileImpact=[this,localEvent,shooter](const auto& shot,ObjectNode* hit,const auto& plan,bool objectHit){
            if(shooter(shot)){kits_.aiProjectileImpact(shot,hit,plan,objectHit);return;}
            if(objectHit){localEvent(AiFireObservation::DirectHit,shot,hit);localEvent(AiFireObservation::IndirectHit,shot);}
        };
    }
    auto observe=[this,notify](AiFireObservation kind,const auto& shot,ObjectNode* target=nullptr){
        auto* owner=shot.firingPlayer?players_.find(*shot.firingPlayer):nullptr;
        if(owner)notify(kind,shot.object->worldPosition(),*owner,owner->controlledObject(),target);
    };
    // handleProjectileFire's forecast runs even for a null Projectile. Only
    // event_firing and the projectile slot registration require an instance.
    auto targetStrength=[this](uint32_t h,const AiLiveInformation* real,ObjectNode& object,AiServerVehiclePositions* station){
        if(real)return station?station->physical(object).strengthType(h):soldiers.primary().physical(object).strengthType(h);
        return station?station->knownStrengthType(h):soldiers.knowledge().physical(h).strengthType();
    };
    auto forecast=[this,targetStrength](AiBotMainOwner& bot){
        const auto* own=soldiers.information().lookup(bot.currentEquipment);
        if(!own||!(own->flags&16u))return;
        auto* seen=bot.vision.find(bot.firing.target);
        const auto* known=soldiers.knowledge().world().lookup(bot.firing.target);
        const auto* real=soldiers.information().lookup(bot.firing.target);
        if(!seen||(!known&&!real))return;
        if(!((real?real->flags:known->flags())&1u))return;
        auto& target=real?*real->object:known->object();
        int index=-1;
        std::shared_ptr<AiFireWeapon> weapon;
        if(auto* station=vehicle(*own->object)){
            if(const auto active=station->activeFirearm(own->handle)){
                index=int(active->slot);weapon=station->fireWeapon(own->handle,index);
            }
        }else if(soldiers.primary().identity(*own->object)){
            auto& armament=soldiers.primary().armament(*own->object);
            index=armament.activeWeapon(own->handle);
            if(index>=0)weapon=armament.weapon(own->handle,index);
        }
        if(weapon){
            auto* observed=vehicle(target);
            if(!observed&&!soldiers.primary().identity(target))return;
            const int strength=targetStrength(bot.firing.target,real,target,observed);
            originalAiForecastProjectile(*seen,unsigned(index),weapon->definition().battleStrength,strength);
        }
    };
    projectiles.aiFired=[this,shooter,observe,forecast,&slots](const auto& shot){
        if(auto* bot=shooter(shot)){
            demand(shot.object&&shot.objectId,"Hosted AI firing requires the projectile's ObjectManager identity");
            bool track=false;
            const auto predicted=originalAiEventFiring(bot->firing,bot->fireCorrection,track,*shot.objectId,shot.object->worldPosition(),time_);
            if(track)slots.add(bot->id(),*shot.object,predicted);
            forecast(*bot);
        }
        observe(AiFireObservation::Shot,shot);
    };
    soldiers.virtualInfantryShot=[this,roster,&main,uniform=std::move(uniform),notify,forecast,targetStrength](
            AiBotMainOwner& bot,const AiLiveInformation& own,uint32_t h,AiBotRuntimeEntry& targetBot,unsigned slot,const AiFireWeapon& gun){
        auto* station=vehicle(*own.object);
        auto* known=soldiers.knowledge().world().lookup(h);
        const auto* real=soldiers.information().lookup(h);
        if(!real&&(!known||known->observerSide()!=bot.side))return false;
        auto& object=real?*real->object:known->object();
        const auto flags=real?real->flags:known->flags();
        if(!(flags&1u))return false;
        auto* targetVehicle=vehicle(object);
        auto& primary=soldiers.primary();
        if(!targetVehicle&&(!primary.identity(object)||object.parent))return false;
        if(station){
            if(!station->supportsOrdinaryMountedFire(*own.object))return false;
        }else if(!originalAiHostedVirtualHandWeaponSupported(gun))return false;
        // The map is keyed by the target AIObject. Its slot and original BotMain
        // must agree even if the retained plan's target changed equipment.
        const auto i=std::find_if(roster.begin(),roster.end(),[&](auto* record){return &record->lifecycle().schedule()==&targetBot;});
        demand(i!=roster.end(),"Virtual shot target lost its registered BotMain");
        auto& victim=(*i)->bot();
        auto* seen=bot.vision.find(h);
        const AiInformationUnitState* defence=nullptr;
        if(flags&8u){
            if(real)defence=targetVehicle?&targetVehicle->unit(object).information(h):&primary.unit(object).information(h);
            else defence=targetVehicle?&targetVehicle->knownUnit(h):&soldiers.knowledge().unit(h).state();
        }
        const int strength=targetStrength(h,real,object,targetVehicle);
        AiVirtualShotTarget target{defence,strength,real?real->types:known->types(),victim.id(),[&]{
            if(real)return targetVehicle?targetVehicle->physical(object).maximumHealth(h):primary.physical(object).maximumHealth(h);
            return targetVehicle?targetVehicle->knownMaximumHealth(h):soldiers.knowledge().physical(h).maximumHealth();
        }};
        auto& runtime=main.bots().runtime();
        const int ownStrength=station?station->physical(*own.object).strengthType(own.handle):primary.physical(*own.object).strengthType(own.handle);
        const bool hit=originalAiRegisterVirtualShot(runtime,bot.id(),ownStrength,
            gun.definition(),slot,target,seen,uniform,[&main]{return main.turnSettings().botSkill;});
        const auto targetPoint=real?real->position():known->position();const V3 end={targetPoint[0],targetPoint[1],targetPoint[2]};
        if(hit){
            const auto pos=own.position();const V3 start={pos[0],pos[1],pos[2]};
            const auto& battle=station?station->unit(*own.object).information(own.handle).battle:primary.unit(*own.object).information(own.handle).battle;
            victim.incomingFire.eventProjectile(originalAiProjectileFireObject(AiFireObservation::DirectHit,start,end,battle,float(time_())),own.handle);
            const float radius=real?(targetVehicle?targetVehicle->physical(object).radius(h):primary.physical(object).radius(h)):
                (targetVehicle?targetVehicle->knownRadius(h):soldiers.knowledge().physical(h).radius());
            const auto point=originalAiVirtualHitPoint(start,end,radius);
            const auto material=targetVehicle?targetVehicle->physicalMaterial(object):actors.definition(primary.actor(object)).material;
            main.effects().enqueue({point.x,point.y,point.z},gun.definition().material,material);
        }else{
            // Retail rotates the XZ direction and chooses the miss radius using
            // two draws. Its ground-effect Y comes from an unwritten stack slot.
            (void)uniform();(void)uniform();
        }
        forecast(bot);
        auto& shooter=roster.at(bot.id())->lifecycle().player();
        notify(AiFireObservation::Shot,end,shooter,shooter.controlledObject(),nullptr);
        notify(AiFireObservation::IndirectHit,end,shooter,own.object,nullptr);
        return true;
    };
    kits_.aiProjectileImpact=[this,shooter,observe,information,&slots](const auto& shot,ObjectNode* hit,const auto& plan,bool objectHit){
        auto* bot=shooter(shot);
        ObjectNode* target=hit?&hit->root():nullptr;
        auto* seen=bot&&target?bot->vision.find(information(*target,bot->side)):nullptr;
        if(seen&&plan.giveDirectDamage&&shot.firingWeapon){
            const auto item=inventory_.items.find(canonical(shot.firingWeapon->name));
            if(item!=inventory_.items.end()){
                const auto ai=item->second.properties.find("aitemplate");
                if(ai!=item->second.properties.end())if(auto weapon=weaponTemplates_.named(ai->second)){
                    const int slot=originalAiWeaponSlot(weapon->activationInput.value(),weapon->fireInput.value());
                    const auto* real=soldiers.information().information(*target);
                    if(slot>=0&&real&&(real->flags&1u)){
                        auto* v=vehicle(*target);
                        const int type=v?v->physical(*target).strengthType(real->handle):soldiers.primary().physical(*target).strengthType(real->handle);
                        originalAiConfirmProjectileDamage(*seen,unsigned(slot),weapon->battleStrength,type);
                    }
                }
            }
        }
        if(objectHit)observe(AiFireObservation::DirectHit,shot,hit);
        if(bot){
            if(seen&&seen->field30)seen->field30=int32_t(uint32_t(*seen->field30)+1u);
            originalAiShotContact(bot->fireCorrection,slots,bot->id(),shot.objectId.value(),hit,plan.point,objectHit,time_);
        }
        if(objectHit)observe(AiFireObservation::IndirectHit,shot);
    };
}

void AiServerSoldiers::giveVirtualDamage(const AiServerDamageHit& hit,AiServerPlacedSpawnWorld& placed){
    if(!hit.target)return;
    const V3 place={hit.position[0],hit.position[1],hit.position[2]};
    if(soldiers.primary().identity(*hit.target)){
        auto& actor=soldiers.primary().actor(*hit.target);
        if(!actor.dead()&&!actor.removed())kits_.damageSoldier(actor,hit.amount,place,{hit.attackerPlayer,hit.thirdInteger>=0,hit.lastFlag});
        return;
    }
    // BotManager resolves the victim's current equipment at delivery time.
    // A soldier who entered a PCO after the shot now has that PCO's armor.
    if(auto* v=vehicle(*hit.target)){
        const auto& graph=v->graph();
        auto& damageWorld=placed.localWorld()?*placed.localWorld():kits_;
        if(auto* body=placed.dynamics(graph))
            damageWorld.damageVehicle(*body,graph.index(*hit.target),hit.amount,place,
                {hit.attackerPlayer,hit.thirdInteger>=0,hit.lastFlag});
    }
}

void AiServerSoldiers::updateBotSpawns(float dt,RespawnClock& clock,PlayerManager& manager,
        AiServerPlacedSpawnWorld& placed,const SoldierSpawnCatalog& catalog,const ConquestState& game,
        const PlayerControlServices& controls,const std::function<uint32_t()>& random,
        const std::function<void(SoldierPlayerOwner&)>& spawned,
        const std::function<void(SoldierPlayerOwner&,std::unique_ptr<SoldierPreview>)>& retain,
        const AiServerPlacedSpawnWorld::AdmitSpawnStation& admitSeat,
        std::vector<RespawnPlayer*> ordered,const RespawnClock::SpawnAttempt& spawnLocal){
    if(!game.playing())return;
    demand(ordered.empty()||bool(spawnLocal),"Local players need a spawn callback in the shared server poll");
    for(auto* p:manager.players())ordered.push_back(&p->respawnState());
    clock.update(dt,ordered,[&](RespawnPlayer& state){
        auto* record=manager.findId(state.id);
        if(!record||&record->respawnState()!=&state)return spawnLocal(state);
        auto* owner=record->nativeOwner();
        demand(owner && &owner->player==&state && owner->bot,"Bot spawn poll requires actual AI players");
        AiServerSpawnTransactionServices s;
        s.canonicalPlayer=record;s.random=random;s.retain=retain;s.spawned=spawned;
        s.pointInputs=[&](const auto& point,int team){return placed.inputs(point,team);};
        s.pointWorld=[&](const auto& point){return placed.pointWorld(point);};
        s.pointVelocity=[&](const auto& point,V3 at){return placed.pointVelocity(point,at);};
        s.create=[this](const auto& request){return create(request);};
        s.entered=[&](auto& target){actors.enter(*record,target,controls,[this](auto& o){soldiers.entered(o);},random);};
        s.equip=[this](auto& target,const auto& kit){equip(target,kit);};
        s.enterAtSpawn=[&](auto& target){
            placed.enterAtSpawn(target,time_(),[&](auto&,const AiServerSpawnSeat& seat){return placed.transferControl(*record,seat,controls,soldiers.information(),manager,seatTail_?&*seatTail_:nullptr);},admitSeat);
        };
        return originalServerSpawnBot(*owner,catalog,&game,s);
    });
}
}
