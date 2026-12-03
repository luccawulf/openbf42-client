// SPDX-License-Identifier: GPL-3.0-or-later
#include "jeep_live.hpp"
#include "scene_animation.hpp"
#include <set>
namespace bf {
void JeepLiveWorld::validateMovementAction(const PlayerAction& action,bool allowItemMessages){
    uint64_t supported=0;for(unsigned id:{9u,12u,22u,28u,29u})supported|=uint64_t(1)<<(id-8);
    if(allowItemMessages){
        for(unsigned id=14;id<=21;++id)supported|=uint64_t(1)<<(id-8);
        for(unsigned id:{8u,23u,24u,25u})supported|=uint64_t(1)<<(id-8);
    }
    const auto missing=action.payload.buttons&~supported;
    if(missing){
        unsigned bit=0;while(!(missing&(uint64_t{1}<<bit)))++bit;
        throw std::runtime_error("Independent soldier has no handler for input "+std::to_string(bit+8));
    }
    for(auto axis:action.payload.axes)demand(axis<=4095,"Independent action has an invalid original fixed axis");
}
namespace {
SoldierPreviewInput movementInput(const AiPlayerInput& input){
    SoldierPreviewInput out;out.forward=input.get(3);out.strafe=input.get(0);out.mouseX=input.get(4);out.mouseY=input.get(5);
    out.jump=input.test(9);out.walk=input.test(12);out.parachute=input.test(22);out.prone=input.test(28);out.crouch=input.test(29);return out;
}
}
void JeepLiveWorld::validateIndependentEquipment(const SoldierPlayerOwner& owner,bool allowReload){
    demand(owner.hand.inventory&&owner.hand.inventory->kit()&&owner.hand.inventory->selectedItem(),"Independent controlled actor lacks its own authored Kit");
    for(const auto& [slot,item]:owner.hand.inventory->items()){
        (void)slot;const auto& state=item->firearms();
        demand(allowReload||(!state.delayedFirePending()&&state.fireRemaining()<=0&&state.ejectRemaining()<=0&&state.reloadRemaining()<=0&&state.hideRemaining()<=0),
            "Independent actor has a pending unconnected weapon action");
        demand(allowReload||!(state.definition().velocityDependentOnHeat&&state.heat()>.009999999776482582f),
            "Independent actor has an unconnected charged-weapon release");
        if(!allowReload&&(item->enabled()||item.get()==owner.hand.inventory->selectedItem()))
            demand(state.ammo()!=0,"Independent actor requires an unconnected empty-weapon reload/selection provider");
    }
}
bool JeepLiveWorld::independentRootPlayerActive(int id) const{return independentPlayers.count(id)!=0;}
void JeepLiveWorld::admitIndependentPlayerCamera(int id,const PlayerFreeCameraDefinition& definition,const M4& placement){
    auto* owner=playerOwners_.find(id);demand(owner&&owner->bot&&!independentRootPlayerActive(id),"Camera admission requires a registered unspawned independent owner");
    owner->admitFreeCamera(std::make_unique<PlayerFreeCamera>(definition,placement));
}
bool JeepLiveWorld::playerFreeCameraObject(const ObjectNode& object)const{
    for(const auto& owner:playerOwners_.records())if(owner->freeCamera()&&&owner->freeCamera()->object()==&object)return true;
    return false;
}
void JeepLiveWorld::activateIndependentRootPlayer(int id,PlayerAction first){
    validateMovementAction(first);auto* owner=playerOwners_.find(id);
    demand(lifecycle&&weapons&&owner&&owner->bot&&!independentRootPlayerActive(id),"Independent root activation requires a configured unique player");
    auto* actor=owner->soldier();demand(owner->player.alive&&actor&&!actor->dead()&&!actor->removed()&&!actor->seated()&&actor->healthEnabled()&&actor->projectileGeometry(),
        "Independent root activation requires an actual living soldier, health and authored hit skeleton");
    demand(actor->canBeginPlayerSimulation(),"Independent actor lacks recovered root input/water/phase providers");validateIndependentEquipment(*owner);
    independentPlayers[id].actions.pushBack(std::move(first));
    actor->observeDeath([this,id]{killedIndependentPlayer(id);});
    bindSoldierDamageFeedback(*actor);
}
void JeepLiveWorld::queueIndependentPlayerAction(int id,PlayerAction action){
    validateMovementAction(action);auto found=independentPlayers.find(id);
    demand(found!=independentPlayers.end(),"Independent action has no activated player owner");
    found->second.actions.pushBack(std::move(action));
}
std::optional<V3> JeepLiveWorld::playerObjectNameTagOffset(ObjectNode& object) const{
    const auto model=modelForObject(object);if(!model)return {};
    auto& graph=bodies.at(*model)->graph;
    for(auto* p=&object;p;p=p->parent)if(auto index=graph.findIndex(*p)){
        const auto& node=graph.model.nodes[*index];if(node.type!="playercontrolobject")continue;
        return node.properties.count("setnametagoffset")?node.vector("setnametagoffset"):V3{0,0,0};
    }
    return {};
}
ObjectNode* JeepLiveWorld::playerControlledObject(int id) const{
    if(id==player.id){
        if(lifecycle&&!player.alive)return const_cast<ObjectNode*>(&deathCameraObject);
        if(!currentSoldier||currentSoldier->removed())return nullptr;
        if(auto control=occupiedControlNode())return &occupiedDynamics().graph.nodes[*control]->object;
        return &currentSoldier->state().object;
    }
    const auto* owner=playerOwners_.find(id);
    // The explicitly admitted owner retains BFPlayer's controlled identity
    // independently of alive, including the original pre-alive spawn hook.
    if(owner&&owner->freeCamera())return owner->controlledObject();
    // Legacy callers without actual camera inputs remain outside manager
    // admission; null is not evidence of an absent camera AI component.
    return owner&&independentRootPlayerActive(id)&&owner->player.alive&&owner->soldier()&&!owner->soldier()->removed()?&owner->soldier()->state().object:nullptr;
}
void JeepLiveWorld::updatePlayerCombatArea(RespawnPlayer& state,SoldierPreview& actor,CombatAreaState& area){
    if(!state.alive)return;
    auto* controlled=playerControlledObject(state.id);
    demand(controlled,"Living player's combat-area check has no controlled object");
    const auto p=controlled->worldPosition();
    const auto boundary=area.update(1.f/30,combatSettings,true,p,terrain.materialAt(p.x,p.z),
        {terrain.worldSize,terrain.worldSize},state.returnVehicleId);
    if(boundary.damage<=0)return;
    // GameServer 0x3f89f4 checks the guided return ID (+7c). Ordinary seats
    // keep -1 and damage the primary soldier (+78), including aircraft.
    if(boundary.target==CombatAreaDamageTarget::PrimarySoldier){
        damageSoldier(actor,boundary.damage,{0,0,0},{});return;
    }
    if(auto model=modelForObject(*controlled)){
        auto& body=*bodies.at(*model);const auto node=body.graph.findIndex(*controlled);
        if(auto* armor=body.armorFor(*node)){
            armor->lastHitPlace=-controlled->worldPosition();armor->damage(boundary.damage);
        }
    }
}
std::vector<SoldierPreview*> JeepLiveWorld::ordinarySoldiers() const{
    auto out=retainedSoldiers();
    for(const auto& owner:playerOwners_.records())if(owner->bot&&independentRootPlayerActive(owner->player.id)&&!owner->player.alive&&owner->soldier())out.push_back(owner->soldier());
    return out;
}
void JeepLiveWorld::killedIndependentPlayer(int id){
    auto* owner=playerOwners_.find(id);demand(owner&&independentRootPlayerActive(id),"Death lost its independent player owner");
    if(!owner->player.alive)return;
    if(owner->freeCamera()){
        demand(owner->soldier()&&owner->controlledObject()==&owner->soldier()->state().object,"Independent death lost its on-foot controlled object");
        PlayerFreeCamera::validateDeath(owner->controlledObject()->worldTransform(),owner->soldier()->state().physics.velocity);
    }
    dropIndependentPlayerKit(*owner);respawnClock.killed(owner->player);
    if(playerScored)playerScored(id,owner->player.team,owner->soldier()->deathScoreEvent());
    // killPlayer0x3f4b24..78 changes controlled PCO before its later manager
    // death notification. The retained corpse keeps its own AI identity.
    if(owner->freeCamera())owner->enterDeathCamera();
    if(conquest)conquest->playerDied(owner->player.team,true);
    if(independentPlayerDied)independentPlayerDied(id);
}
void JeepLiveWorld::configureIndependentPlayerSpawns(IndependentPlayerSpawnProviders providers){
    demand(lifecycle&&weapons&&!independentSpawnProviders&&providers.create&&providers.random&&providers.spawned,
        "Independent spawn requires actual creation, shared random and notification providers");
    independentSpawnProviders=std::move(providers);
}
void JeepLiveWorld::admitIndependentPlayerSpawns(int id,PlayerAction first){
    validateMovementAction(first);auto* owner=playerOwners_.find(id);
    demand(independentSpawnProviders&&owner&&owner->bot&&!owner->player.alive&&!owner->soldier()&&!independentRootPlayerActive(id),
        "Automatic independent admission requires a configured unspawned owner");
    auto& entry=independentPlayers[id];entry.automaticSpawns=true;entry.actions.pushBack(std::move(first));
}
void JeepLiveWorld::preflightIndependentSpawns() const{
    for(const auto& owner:playerOwners_.records())if(owner->bot&&!owner->player.alive&&owner->player.requestedGroup&&independentRootPlayerActive(owner->player.id)&&independentPlayers.at(owner->player.id).automaticSpawns){
        demand(independentSpawnProviders&&owner->requestedKit,"Independent spawn request lacks required providers or kit selection");
        demand(!owner->soldier()||owner->soldier()->dead(),"Independent dead player still owns a living actor");
        demand(!owner->hand.kitRoot&&(!owner->hand.inventory||!owner->hand.inventory->kit()),"Independent dead owner retained a held Kit");
        auto skin=spawns.soldierTemplates.find(owner->player.team);auto kit=spawns.kits.find({owner->player.team,*owner->requestedKit});
        demand(skin!=spawns.soldierTemplates.end()&&kit!=spawns.kits.end(),"Independent spawn requires authored team soldier and requested Kit");
        validateIndependentSpawnKit(kit->second);
        auto group=spawns.groups.find(owner->player.requestedGroup);
        if(group!=spawns.groups.end()&&group->second.team==owner->player.team&&group->second.active&&!group->second.disableBots)
            for(auto index:group->second.points){const auto& point=spawns.points.at(index);
                demand(!point.enterOnSpawn&&!point.aiEnterOnSpawn&&!point.parachute,"Independent enter-on-spawn/paratrooper providers are not connected");}
    }
}
bool JeepLiveWorld::attemptIndependentSpawn(RespawnPlayer& player){
    auto active=independentPlayers.find(player.id);
    if(active==independentPlayers.end()||!active->second.automaticSpawns)return false;
    auto* owner=playerOwners_.find(player.id);demand(owner&&independentSpawnProviders,"Independent spawn lost its actual owner/providers");
    AiServerSpawnTransactionServices services;
    services.pointInputs=[this](const auto& point,int){return spawnInputs(point);};
    services.pointWorld=[this](const auto& point){return spawnWorld(point);};
    services.pointVelocity=[this](const auto& point,V3 position){
        auto& body=*bodies.at(vehicleForSpawnPoint(point).value());
        return rootTangentSpeed(position,body.graph.nodes.front()->object.worldPosition(),body.body.linear.velocity,body.body.angular.velocity);
    };
    services.random=[this]{return independentSpawnProviders->random();};
    services.create=[this](const auto& request){return independentSpawnProviders->create(request);};
    services.retain=[this](auto& playerOwner,auto old){
        old->observeDeath({});old->observeDamage({});old->observeHandWeaponInput({});old->observeWeaponAnimation({});old->observeWeaponVisual({});
        retainedSoldiers_.push_back(std::move(old));
        if(independentSoldierRetained)independentSoldierRetained(playerOwner.player.id,*retainedSoldiers_.back());
    };
    services.entered=[this](auto& playerOwner){
        playerOwner.soldier()->observeDeath([this,id=playerOwner.player.id]{killedIndependentPlayer(id);});
        bindSoldierDamageFeedback(*playerOwner.soldier());
        if(independentSpawnProviders->entered)independentSpawnProviders->entered(playerOwner);
    };
    services.equip=[this](auto& playerOwner,const auto& kit){createIndependentSpawnKit(playerOwner,kit);};
    services.spawned=[this](auto& spawned){independentSpawnProviders->spawned(spawned);};
    return originalServerSpawnBot(*owner,spawns,conquest.get(),services);
}
bool JeepLiveWorld::beginIndependentPlayerNormal(SoldierPlayerOwner& owner,const AiPlayerInput& packet,double gameTime){
    auto& actor=*owner.soldier();actor.setWorldTime(gameTime);actor.advanceVehicleMessages(1.f/30);
    auto input=movementInput(packet);
    if(owner.hand.inventory&&owner.hand.inventory->hasActiveParts())input.equipmentActions=activeKitActions(packet);
    input.fire=packet.test(8);input.alternateFire=packet.test(23);prepareIndependentWeaponInput(owner,input,gameTime);
    const bool updated=actor.beginPlayerSimulation(input);
    updateIndependentWeaponNormal(owner);
    return updated;
}
void JeepLiveWorld::stepPlayers(SoldierPreview& local,const JeepLiveInput& requested){
    // Validate the full admitted slice before input, queue, object or world
    // clocks mutate. This mode is explicitly opt-in, not the default viewer.
    auto cohort=retainedSoldiers();cohort.push_back(&local);
    for(const auto& owner:playerOwners_.records())if(owner->bot&&independentRootPlayerActive(owner->player.id)&&owner->soldier())cohort.push_back(owner->soldier());
    if(sharedSoldierGridUpdates)SoldierPreview::validateGridCohort(cohort);
    else for(auto* actor:cohort)demand(actor&&!actor->worldGridObjectId(),"Soldier with world grid identity requires the enabled shared cohort phase");
    demand(!driving()&&!local.seated()&&!requested.use&&!requested.seat,"Independent root cohort lacks mounted/entry control providers");
    demand(local.removed()||local.canBeginPlayerSimulation(),"Local cohort actor lacks recovered root input/water/phase providers");
    demand((requested.soldier.forward==0||std::abs(requested.soldier.forward)==1)&&(requested.soldier.strafe==0||std::abs(requested.soldier.strafe)==1),"Unsupported local preview analog movement");
    for(const auto& owner:playerOwners_.records())if(owner->bot){
        if(!independentRootPlayerActive(owner->player.id)){demand(!owner->player.alive&&!owner->soldier(),"Independent active player requires recovered multi-player simulation providers");continue;}
        if(owner->player.alive){auto* actor=owner->soldier();demand(actor&&!actor->dead()&&actor->canBeginPlayerSimulation(),"Independent living player lost its admitted root actor");validateIndependentEquipment(*owner);}
    }
    preflightIndependentSpawns();
    auto in=requested;playerOwners_.find(player.id)->bindLocalSoldier(local);currentSoldier=&local;
    local.observeDeath([this,&local]{killed(local);});local.setWorldTime(double(ticks)/30);updatePlayer(local,false);
    filterArtilleryInput(in);local.advanceVehicleMessages(1.f/30);weaponInput(in);
    auto localInput=in.soldier;prepareSoldierWeaponInput(localInput,in.fire,in.altFire);
    std::set<SoldierPreview*> normalDone;
    if(!local.removed()){local.beginPlayerSimulation(localInput);normalDone.insert(&local);}
    if(local.removed()&&local.healthEnabled()&&local.obstacleArmor()->destroyed)destroySoldierObject(local);
    weaponUpdateLocalPlayer();
    // Original PlayerManager registration order; IDs are not sorting keys.
    for(const auto& owner:playerOwners_.records())if(owner->bot&&independentRootPlayerActive(owner->player.id)){
        auto decoded=independentPlayers.at(owner->player.id).actions.consume();owner->aiInput=decoded.input;
        if(!owner->player.alive||!owner->soldier())continue;
        auto& actor=*owner->soldier();beginIndependentPlayerNormal(*owner,decoded.input,double(ticks)/30);normalDone.insert(&actor);
        // simulatePlayerPhysics re-queries the controlled object after input
        // and normal updates; a killed actor now belongs to ordinary managers.
        if(!owner->player.alive&&actor.playerSimulationPending())actor.releasePlayerSimulation();
    }
    for(auto* body:bodies)body->updateArmor(1.f/30);
    for(auto& body:passive){body->controlRotations({},{});if(body->tracked())body->trackedInput(false,{});else if(body->ship())body->shipInput(false,{});else body->input(false,0,0);}
    for(auto& jeep:jeeps){jeep->physics.controlRotations({},{});jeep->physics.input(false,0,0);}
    if(enginesUpdated)enginesUpdated();
    for(auto* corpse:ordinarySoldiers()){
        corpse->setWorldTime(double(ticks)/30);if(!normalDone.count(corpse))corpse->updateRetainedNormal(1.f/30);
        if(corpse->removed())destroySoldierObject(*corpse);
    }
    weaponUpdateWorld();
    if(sceneAnimation)sceneAnimation->updateNormal(1.f/30);if(sceneryUpdated)sceneryUpdated();
    if(projectileEnginesUpdated)projectileEnginesUpdated();if(effectsUpdated)effectsUpdated(1.f/30);
    if(local.playerSimulationPending())local.integratePlayerSimulation();
    for(const auto& owner:playerOwners_.records())if(owner->bot&&independentRootPlayerActive(owner->player.id)&&owner->soldier()&&owner->soldier()->playerSimulationPending()){
        if(owner->player.alive)owner->soldier()->integratePlayerSimulation();else owner->soldier()->releasePlayerSimulation();
    }
    worldStep(local);
    if(local.playerSimulationPending())local.finishPlayerSimulation(collisions.frameStamp(),[&](float dt){collisions.gatherSoldier(local,dt);});
    for(const auto& owner:playerOwners_.records())if(owner->bot&&independentRootPlayerActive(owner->player.id)&&owner->soldier()&&owner->soldier()->playerSimulationPending()){
        auto& actor=*owner->soldier();if(owner->player.alive)actor.finishPlayerSimulation(collisions.frameStamp(),[&](float dt){collisions.gatherSoldier(actor,dt);});else actor.releasePlayerSimulation();
    }
    updateRespawns(local);
    deliverBlastDamage();
    // gameStatusPlaying respawns0x3f824c precede living-player desertion
    // checks0x3f88a4. Its elapsed clock remains player-owned across death.
    for(const auto& owner:playerOwners_.records())if(owner->player.alive&&owner->soldier()&&(!owner->bot||independentRootPlayerActive(owner->player.id))){
        auto& area=owner->bot?independentPlayers.at(owner->player.id).combat:combatArea;
        updatePlayerCombatArea(owner->player,*owner->soldier(),area);
    }
    advanceConquestTickets(local,1.f/30);for(auto* body:bodies)body->finishFrame();projectileFinish();++ticks;
}
}
