// SPDX-License-Identifier: GPL-3.0-or-later
#include "jeep_live.hpp"
#include "ai_server_spawn_selection.hpp"
#include "land_sea_controls.hpp"
#include "vehicle_console_enums.hpp"
#include <cmath>
namespace bf {
namespace {
void resolveSpawnerTemplates(ObjectSpawnerState& state,const VehicleModels& catalog){
    // 0x150928..1509cc resolves the authored names at construction. Null
    // lookups never enter the runtime map; keep the source definition intact.
    for(auto i=state.definition.templates.begin();i!=state.definition.templates.end();)
        if(catalog.absentSpawnTemplates.count(i->second))i=state.definition.templates.erase(i);
        else ++i;
}
}
void JeepLiveWorld::configureVehicleSpawners(int capacity,int players) {
    demand(vehicleSpawners.empty()&&ticks==0,"Vehicle spawners require fresh world initialization");
    demand(capacity>0&&players>=0,"Invalid server player capacity/count");
    spawnerCapacity=capacity;spawnerPlayers=players;
    std::map<const VehicleSpawnerPlacement*,size_t> initial;
    for(size_t i=0;i<bodies.size();++i)if(const auto& p=modelDefinition(i).spawnPlacement)initial.emplace(p.get(),i);
    for(size_t i=0;i<bodies.size();++i)if(const auto& p=modelDefinition(i).spawnPlacement) {
        if(p->parent&&!initial.count(p->parent.get()))continue; // Reduced standalone fixtures.
        auto live=std::make_unique<LiveSpawner>(p,players,capacity);
        resolveSpawnerTemplates(live->state,vehicleCatalog);
        live->state.setTeam(p->team,3);live->state.groupId=p->groupId;
        if(p->parent)live->parent=initial.at(p->parent.get());
        live->state.adoptInitial(0,i,players,capacity);
        if(modelDefinition(i).nodes.front().type=="playercontrolobject")
            unusedVehicles.emplace(i,UnusedVehicle{live.get(),p->definition.timeToLive});
        initialVehicleSpawners.emplace(i,vehicleSpawners.size());vehicleSpawners.push_back(std::move(live));
    }
    // A placement is still an ObjectSpawner when its current team has no
    // resolved template and therefore no initial vehicle to adopt. Retain
    // the actual empty slots and initial -1 delay so ControlPoint setTeam /
    // setActive can later select its authored faction alternative. Original
    // frame0x1512a4 publishes a null result on an unresolved team; it does not
    // remove the spawner from the frame-update manager.
    for(const auto& p:vehicleCatalog.unspawnedPlacements) {
        if(p->parent&&!initial.count(p->parent.get()))continue;
        auto live=std::make_unique<LiveSpawner>(p,players,capacity);
        resolveSpawnerTemplates(live->state,vehicleCatalog);
        live->state.setTeam(p->team,3);live->state.groupId=p->groupId;
        if(p->parent)live->parent=initial.at(p->parent.get());
        vehicleSpawners.push_back(std::move(live));
    }
}
void JeepLiveWorld::registerProjectileSpawners(uint64_t owner,const VehicleModel& model,VehicleCollisionGraph& graph){
    // ObjectSpawner::init0x150f14 registers after SimpleObject::init. These
    // child instances use constructor delay/team, not map initial-state -1.
    for(const auto& declaration:model.spawnChildren){
        for(const auto& [team,target]:declaration->definition.templates){
            (void)team;demand(vehicleCatalog.spawnTemplates.count(target)||vehicleCatalog.absentSpawnTemplates.count(target),
                ("Unloaded projectile ObjectSpawner target: "+target).c_str());
        }
    }
    for(const auto& declaration:model.spawnChildren){
        auto live=std::make_unique<LiveSpawner>(declaration,spawnerPlayers,spawnerCapacity);
        resolveSpawnerTemplates(live->state,vehicleCatalog);
        live->externalObject=&graph.nodes.at(declaration->parentNode)->object;live->externalOwner=owner;
        vehicleSpawners.push_back(std::move(live));
    }
}
void JeepLiveWorld::removeProjectileSpawners(uint64_t owner){
    for(auto& live:vehicleSpawners)if(live->externalOwner==owner&&!live->retired){
        // destroy0x150d6c removes frame registration, wakes each surviving
        // spawned PhysicsNode (+d4), then clears the last PCO hold byte.
        // Spawned objects survive their spawner; do not destroy the child.
        for(const auto& id:live->state.slots)if(id&&*id<bodies.size()&&!modelRemoved(*id))
            bodies[*id]->body.sleepiness=bodies[*id]->parameters.framesBeforeSleep;
        if(live->state.lastSpawned)spawnerHolds.dropSpawnedObject(*live->state.lastSpawned);
        live->state.holding=false;live->retired=true;live->externalObject=nullptr;
    }
}
M4 JeepLiveWorld::vehicleSpawnerWorld(const LiveSpawner& live) const {
    const auto& p=*live.placement;
    if(live.externalObject)return live.externalObject->worldTransform();
    return live.parent?originalMatrixMultiply(p.relative,modelWorld(*live.parent,p.parentNode)):p.relative;
}
void JeepLiveWorld::setVehicleSpawnerGroup(int group,int team,bool active) {
    for(auto& spawner:vehicleSpawners)if(!spawner->retired&&spawner->state.groupId==group) {
        spawner->state.setTeam(team,1);spawner->state.setActive(active,spawnerPlayers,spawnerCapacity);
    }
}
std::optional<size_t> JeepLiveWorld::latestVehicleForPlacement(size_t initial) const {
    const auto i=initialVehicleSpawners.find(initial);
    if(i==initialVehicleSpawners.end())return initial<bodies.size()?std::optional<size_t>{initial}:std::nullopt;
    return vehicleSpawners.at(i->second)->state.lastSpawned;
}
void JeepLiveWorld::queueVehicleSpawnPointRemoval(size_t vehicle,size_t ancestor){
    if(!lifecycle)return;
    const auto& graph=bodies.at(vehicle)->graph;
    // BFSpawnPoint::immediateDestroy unregisters the concrete child, even
    // if its spawner has since produced another instance of the same template.
    for(const auto& [id,group]:spawns.groups)for(auto index:group.points){
        const auto& point=spawns.points.at(index);
        if(point.vehicle!=int(vehicle)||!graph.modelIndex.contains(ancestor,point.node))continue;
        const auto identity=reinterpret_cast<uintptr_t>(&graph.nodes.at(point.node)->object);
        deferObjectRemoval(identity,[this,index]{spawns.removePoint(index);});
    }
}
void JeepLiveWorld::retireSpawnerVehicle(size_t model) {
    auto& body=*bodies.at(model);
    auto& root=body.graph.nodes.front()->object;if(root.destroyed)return;
    for(auto* soldier:allSoldiers())if(soldier->seated()&&body.graph.findIndex(*soldier->state().object.parent))
        destroySoldierObject(*soldier);
    if(body.armorExpired)queueVehicleSpawnPointRemoval(model,0);
    for(auto& [node,armor]:body.armor){(void)node;armor.removed=true;}
    for(auto& node:body.graph.nodes){node->object.flags|=1;node->object.destroyed=true;}
    // BObject::destroy0x7fc264 disables immediately, while ObjectManager
    // 0x1a4ee4 queues the destructor for the normal-phase drain0x1a4f34.
    // Keep stable native storage, but defer its external registrations/pools.
    deferObjectRemoval(reinterpret_cast<uintptr_t>(&root),[this,model]{
        removeVehicleWeapons(model);collisions.remove(bodies.at(model)->graph);
    });
}
bool JeepLiveWorld::livingFootPlayerWithin(V3 position,float squaredRadius,bool includeBots) const {
    auto nearby=[&](const SoldierPlayerOwner& owner){
        if(!owner.player.alive||(!includeBots&&owner.bot))return false;
        auto* controlled=owner.player.id==player.id?playerControlledObject(player.id):owner.controlledObject();
        if(!controlled||controlled->templateClass!=0x9493)return false;
        const V3 d=controlled->worldPosition()-position;
        return std::fma(d.z,d.z,std::fma(d.x,d.x,d.y*d.y))<squaredRadius;
    };
    if(hostedDamagePlayers.empty()){
        for(const auto& owner:playerOwners_.records())if(nearby(*owner))return true;
    }else for(const auto* owner:hostedDamagePlayers)if(nearby(*owner))return true;
    return false;
}
std::optional<size_t> JeepLiveWorld::createSpawnerVehicle(LiveSpawner& spawner,const std::string& name,int team) {
    auto found=vehicleCatalog.spawnTemplates.find(name);
    demand(found!=vehicleCatalog.spawnTemplates.end(),("Unloaded original spawn template: "+name).c_str());
    const auto pose=originalSpawnerVehiclePose(vehicleSpawnerWorld(spawner),spawner.placement->spawnOffset);
    const auto& root=found->second.nodes.front();
    if(root.type=="playercontrolobject"){
        // createObjectOnAllClients 0x3e7104..0x3e7258 reads category and tooltip,
        // then the alive byte, isAIPlayer, and the current controlled template.
        const int category=vehicleCategory(root);
        const auto tip=root.properties.find("settooltiptype");
        const bool wasserfall=tip!=root.properties.end()&&originalToolTipTypeValue(tip->second)==0x24;
        if((category==0||(category==2&&!wasserfall))&&livingFootPlayerWithin(pose.columns[3].xyz,4.f,false))return {};
    }
    auto model=std::make_unique<VehicleModel>(found->second);
    model->spawnPlacement=spawner.placement;model->spawner=spawner.placement->name;model->team=unsigned(team);
    model->world=pose;
    return addSpawnedVehicle(std::move(model));
}
size_t JeepLiveWorld::addSpawnedVehicle(std::unique_ptr<VehicleModel> model){
    auto& definition=*model;createdVehicleModels.push_back(std::move(model));
    const size_t id=addVehicle(definition);
    registerVehicleWeapons(id);
    registerVehicleSupplies(id);
    for(const auto& declaration:definition.spawnChildren) {
        auto placement=std::make_shared<VehicleSpawnerPlacement>(*declaration);
        placement->parent=definition.spawnPlacement;
        auto child=std::make_unique<LiveSpawner>(placement,spawnerPlayers,spawnerCapacity);
        resolveSpawnerTemplates(child->state,vehicleCatalog);
        child->parent=id;child->state.groupId=placement->groupId;
        // These are newly constructed authored children during a running
        // game. Their constructor already applies template team/start delay;
        // setTeam(...,3) would falsely force the initial-state -1 sentinel.
        demand(child->state.team==placement->team,"Nested spawner lost its authored team");
        vehicleSpawners.push_back(std::move(child));
    }
    return id;
}
const ModItemPlacement* JeepLiveWorld::itemPlacement(const std::string& item,const std::string& projectile){
    const auto key=std::make_pair(item,projectile);
    auto entry=itemPlacements.find(key);
    if(entry==itemPlacements.end()){
        if(!itemDeploy)return nullptr;
        entry=itemPlacements.emplace(key,itemDeploy(item,projectile)).first;
    }
    return entry->second?&*entry->second:nullptr;
}
V3 JeepLiveWorld::clipFootCamera(V3 pivot,V3 eye){
    const V3 delta=eye-pivot;
    const float reach=simd_length(delta);
    if(reach<=.01f)return eye;
    GridSegmentResults roots;
    scenery.pointSegmentQuad(pivot,delta,roots);scenery.pointSegmentBinary(pivot,delta,roots);
    GridSegmentSortState order;sortGridSegmentResults(roots,order);
    CollisionTraversalContext context;
    auto hit=originalRootObjectIntersection(pivot,delta,roots,context,[](ObjectNode& node){
        return !node.destroyed&&!(node.flags&1);
    });
    if(!hit)return eye;
    return pivot+delta*std::clamp((simd_distance(hit->point,pivot)-.2f)/reach,0.f,1.f);
}
bool JeepLiveWorld::placementObstructed(const VehicleWeaponDefinition& weapon,SoldierPreview& actor){
    const auto* placement=itemPlacement(weapon.name,weapon.projectile);
    if(!placement||placement->vehicleCheckDepth==0)return false;
    auto& soldier=actor.state().object;
    const auto& pose=soldier.worldTransform();
    auto blocked=[&](V3 start,V3 ray){
        GridSegmentResults roots;collisions.pointSegmentQuad(start,ray,roots,VerticalSegmentCells::All);collisions.pointSegmentBinary(start,ray,roots);
        sortGridSegmentResults(roots,placementQuerySort);CollisionTraversalContext context;
        return bool(originalRootObjectIntersection(start,ray,roots,context,[&](ObjectNode& node){
            if(&node.root()==&soldier.root()||node.destroyed||(node.flags&1))return false;
            if(findSoldier(reinterpret_cast<uintptr_t>(&node)))return true;
            auto resolved=collisions.resolve(reinterpret_cast<uintptr_t>(&node));
            return resolved&&resolved->first&&resolved->first->graph.model.nodes[resolved->second].type=="playercontrolobject";
        }));
    };
    // BFV 679150 uses only projectilePosition.z in these two segments.
    const V3 origin=pose.columns[3].xyz,forward=pose.columns[2].xyz*placement->rootOffset.z;
    return blocked(origin,forward)||blocked(origin+forward,-pose.columns[1].xyz*placement->vehicleCheckDepth);
}
bool JeepLiveWorld::placeItemVehicle(const VehicleWeaponShot& shot,SoldierPreview& actor,uint64_t itemOwner){
    const auto* placement=itemPlacement(shot.weapon,shot.projectile);
    if(!placement)return false;
    const auto name=canonical(placement->vehicleTemplate);
    const VehicleModel* target=nullptr;
    if(const auto native=vehicleCatalog.weaponTargets.find(name);native!=vehicleCatalog.weaponTargets.end())target=&native->second;
    else if(const auto spawn=vehicleCatalog.spawnTemplates.find(name);spawn!=vehicleCatalog.spawnTemplates.end())target=&spawn->second;
    if(!target||target->nodes.empty()||target->nodes.front().type!="playercontrolobject")return false;
    auto pose=originalMatrixMultiply(placementTransform(placement->rootOffset,V3{}),actor.state().object.worldTransform());
    pose.columns[3].y+=placement->worldHeightOffset;
    if(auto stowed=stowedItemVehicles.find(itemOwner);stowed!=stowedItemVehicles.end()){
        const size_t id=stowed->second;auto& restored=*bodies.at(id);
        auto& root=restored.graph.nodes.front()->object;
        demand(restored.inItemInventory&&canonical(restored.graph.model.name)==canonical(placement->vehicleTemplate),
            "Retained equipment identity differs from its hand item");
        if(hostedVehicleRemovalPhase)hostedVehicleRemovalPhase();
        restored.inItemInventory=false;
        root.flags=(root.flags&~1u)|0x400u;
        root.setRootAbsoluteTransformation(pose);
        restored.body.linear.position=pose.columns[3].xyz;
        restored.body.sleepiness=restored.parameters.framesBeforeSleep;
        collisions.add(restored.graph,&restored);
        stowedItemVehicles.erase(stowed);
        if(hostedVehicleCreated)hostedVehicleCreated(id);
        return true;
    }
    auto model=std::make_unique<VehicleModel>(*target);
    model->spawnPlacement.reset();model->spawner.clear();model->team=0;
    // BFV's mag type 3 uses the root DOF for the carried item when requested.
    // deployOnGround=0 retains its transformed Y. Normal vehicle contacts
    // settle the equipment after creation and remain live when it is entered.
    model->world=pose;
    const auto id=addSpawnedVehicle(std::move(model));
    if(!placement->supportMeshNode.empty())
        bodies.at(id)->graph.alignEquipmentSupport(placement->supportMeshNode,vehicleCatalog.meshes);
    if(placement->pickupRadius>0)bodies.at(id)->graph.nodes.front()->object.flags|=0x400u;
    if(hostedVehicleCreated)hostedVehicleCreated(id);
    if(vehicleSpawned)vehicleSpawned(id);
    return true;
}
void JeepLiveWorld::releaseStowedItemVehicle(uint64_t itemOwner){
    auto found=stowedItemVehicles.find(itemOwner);
    if(found==stowedItemVehicles.end())return;
    // BFV FireArms destruction at 67a6b0 releases its retained object.
    const size_t model=found->second;stowedItemVehicles.erase(found);
    bodies.at(model)->inItemInventory=false;retireSpawnerVehicle(model);
}
float JeepLiveWorld::itemPickupRadius(const SoldierInventory& inventory){
    float radius=1.100000023841858f;
    if(itemDeploy||!itemPlacements.empty())for(const auto& [_,item]:inventory.items()){
        const auto& firearm=item->firearms().definition();
        if(const auto* placement=itemPlacement(firearm.name,firearm.projectile))radius=std::max(radius,placement->pickupRadius);
    }
    return radius;
}
bool JeepLiveWorld::pickUpItemVehicle(SoldierPlayerOwner& owner){
    auto* actor=owner.player.id==player.id?currentSoldier:owner.soldier();
    auto& hand=owner.hand;
    if((!itemDeploy&&itemPlacements.empty())||!actor||actor->dead()||actor->seated()||!hand.inventory)return false;
    const V3 position=actor->state().object.worldPosition();
    VehicleDynamics* selected=nullptr;HandWeaponState* receiver=nullptr;uint64_t receiverId=0;
    float nearest=100000.f;
    for(const auto& [slot,item]:hand.inventory->items()){
        auto& firearm=item->firearms();
        const auto* placement=itemPlacement(firearm.definition().name,firearm.definition().projectile);
        if(!placement||!placement->pickupRadius||firearm.ammo()>=firearm.definition().magazineSize)continue;
        auto* handItem=item.get();
        const auto itemId=hand.weaponOwners.at(slot);
        if(stowedItemVehicles.count(itemId))continue;
        const CollisionCandidateRequest query{CollisionCandidateRequest::Kind::Sphere,position,{},placement->pickupRadius,ObjectNode::rootFlag|0x400u};
        collisions.anyRootCandidate(query,[&](VehicleDynamics& candidate){
            if(candidate.removed()||candidate.destroyed()||canonical(candidate.graph.model.name)!=canonical(placement->vehicleTemplate))return false;
            const auto& graph=candidate.graph;
            for(auto* soldier:allSoldiers())if(soldier->seated()&&graph.findIndex(*soldier->state().object.parent))return false;
            if(reservedVehicleStation(graph,0))return false;
            const auto delta=graph.nodes.front()->object.worldPosition()-position;
            const float distance=simd_length_squared(delta);
            if(distance<nearest){nearest=distance;selected=&candidate;receiver=handItem;receiverId=itemId;}
            return false; // Enumerate every admitted root before choosing the nearest one.
        });
    }
    if(!selected)return false;
    auto& root=selected->graph.nodes.front()->object;
    const auto model=modelForObject(root);
    demand(model.has_value(),"Convertible equipment has no live vehicle owner");
    // BFV's preservePickedUpProjectile branch retains the actual emplacement,
    // including its health, mounted rounds, turret state and identity.
    selected->inItemInventory=true;
    root.flags=(root.flags|1u)&~0x400u;
    collisions.remove(selected->graph);
    receiver->firearms().reloadAmmo(1);
    stowedItemVehicles.emplace(receiverId,*model);
    return true;
}
// PlayerControlObject::handleFrameUpdate 0x158800..158d7c. The same PCO
// frame interval feeds this branch and the submarine tail, in that order.
void JeepLiveWorld::updateUnusedVehicle(size_t model,float elapsed) {
    auto found=unusedVehicles.find(model);
    if(found==unusedVehicles.end()||found->second.remaining==-1.f)return;
    auto& lifetime=found->second;
    const auto& spawner=*lifetime.spawner;
    auto& body=*bodies[model];
    auto& graph=body.graph;
    auto& root=graph.nodes.front()->object;
    const auto position=root.worldPosition();
    const bool hasSpawner=!spawner.retired&&(!spawner.parent||!modelRemoved(*spawner.parent));
    auto squaredDistance=[&](V3 other){
        const V3 d=position-other;
        return std::fma(d.z,d.z,std::fma(d.x,d.x,d.y*d.y));
    };
    const auto& settings=spawner.state.definition;
    if(hasSpawner&&std::fabs(float(std::sqrt(double(squaredDistance(vehicleSpawnerWorld(spawner).columns[3].xyz)))))<=settings.distance){
        lifetime.remaining=settings.timeToLive;return;
    }

    const float radius=root.boundingRadius(graph.context);
    const float radiusSquared=radius*radius;
    // BFPlayer::getVehicle is the current controlled object, including when
    // guided control has left the player's soldier in another vehicle.
    const bool nearbySoldier=livingFootPlayerWithin(position,radiusSquared,true);
    if(nearbySoldier||drivenModel()==model||(hostedPlacements&&std::any_of(body.controlObjectIds.begin(),body.controlObjectIds.end(),
        [&](const auto& station){return hostedPlacements->seatOccupied(graph,station.second);}))){
        lifetime.remaining=settings.timeToLive;return;
    }
    if(lifetime.remaining==0.f)
        damageVehicle(body,0,elapsed*(hasSpawner?settings.damageWhenLost:1.f),{0,0,0},{});
    else
        lifetime.remaining=std::max(0.f,lifetime.remaining-elapsed);
    if(combatSettings.outside(position,terrain.materialAt(position.x,position.z),{terrain.worldSize,terrain.worldSize})){
        const auto& pco=graph.model.nodes.front();
        const float rate=pco.properties.count("damageforbeingoutsideworld")?pco.scalar("damageforbeingoutsideworld"):999999.f;
        damageVehicle(body,0,elapsed*rate,{0,0,0},{});
    }
}
void JeepLiveWorld::updateVehicleSpawners(float seconds) {
    // Projection boundary: retail iterates the full object-ID map with a
    // pre-incremented iterator (0x1a2500..1a2548). This catalogue lacks that
    // global successor, so newly registered children remain deferred here.
    // Do not describe this fixed-count projection as recovered manager order.
    const size_t count=vehicleSpawners.size();
    for(size_t i=0;i<count;++i) {
        auto& live=*vehicleSpawners[i];if(live.retired)continue;ObjectSpawnerState::Calls calls;
        calls.players=spawnerPlayers;calls.maxPlayers=spawnerCapacity;
        calls.frameEnabled=!live.parent||(!modelRemoved(*live.parent)&&
            !(bodies[*live.parent]->graph.nodes.at(live.placement->parentNode)->object.flags&1));
        for(auto* node=live.externalObject;node;node=node->parent)
            if(node->destroyed||(node->flags&1)){calls.frameEnabled=false;break;}
        calls.position=vehicleSpawnerWorld(live).columns[3].xyz;
        calls.lookup=[this](uint64_t id)->std::optional<ObjectSpawnerObject>{
            if(id>=bodies.size())return {};
            if(modelRemoved(id))return lookupClaimedKit(id);
            const auto& body=*bodies[id];const auto* armor=body.armorFor(0);
            return ObjectSpawnerObject{body.graph.nodes.front()->object.worldPosition(),armor?std::optional<bool>{armor->destroyed}:std::nullopt};
        };
        calls.retire=[this](uint64_t id){if(!bodies.at(id)->retainingAirborneWreck())retireSpawnerVehicle(id);};
        calls.create=[this,&live](const std::string& name,int team)->std::optional<uint64_t>{
            if(vehicleCatalog.absentSpawnTemplates.count(name))return {};
            return createSpawnerVehicle(live,name,team);
        };
        calls.afterCreate=[this,&live](uint64_t id,int){
            // spawnObject0x151e20..152064: successful count/delay accounting
            // precedes hold binding; outer slot/lastID publication follows.
            if(modelDefinition(id).nodes.front().type=="playercontrolobject")
                unusedVehicles.emplace(id,UnusedVehicle{&live,live.state.definition.timeToLive});
            spawnerHolds.add(bodies,id,live.parent);
            if(hostedVehicleCreated)hostedVehicleCreated(id);
            ++vehicleSpawnCount;if(vehicleSpawned)vehicleSpawned(id);
        };
        calls.afterSlots=[this,&live]{
            // The last ID has now been published. This is part of the SAME
            // admitted frame even if creation consumed the final allowance.
            if(live.state.lastSpawned&&live.state.holding)
                live.state.holding=spawnerHolds.frameSpawnedObject(bodies,*live.state.lastSpawned);
        };
        live.state.frame(seconds,calls);
    }
}
}
