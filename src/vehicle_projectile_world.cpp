// SPDX-License-Identifier: GPL-3.0-or-later
#include "vehicle_projectile_world.hpp"
#include "ce_air_projectile.hpp"
#include "soldier_vehicle_contacts.hpp"
#include "object_identity_registry.hpp"
#include "soldier_explosives.hpp"
#include "artillery_spotting.hpp"
#include <algorithm>
#include <cmath>
#pragma STDC FP_CONTRACT OFF
namespace bf {
struct VehicleProjectileWorld::Entry {
    const VehicleProjectileDefinition* definition=nullptr;
    uint64_t identity=0;
    std::optional<int> firingPlayer;
    int team=0;
    const VehicleWeaponDefinition* firingWeapon=nullptr;
    std::optional<ModProjectileProfile> modProfile;
    VehicleDynamics* proximityTarget=nullptr;
    std::string damageTemplate;
    ObjectIdentityRegistry* registry=nullptr;
    ObjectIdentityEntry registered;
    std::optional<uint32_t> objectId()const{return registry?std::optional<uint32_t>(registered.id):std::nullopt;}
    ~Entry(){if(registry)registry->unregisterObject(registered);}
    ObjectNode pointRoot;
    GeometryBinding pointGeometry;
    PositionalPhysics pointBody;
    std::unique_ptr<ce::AirProjectile> eagleBallistic;
    unsigned eagleTracerHiddenTicks=0;
    uint64_t eagleBirth=0;
    std::optional<uint64_t> eagleSource;
    PointProjectileContacts contacts;
    VehicleModel model;
    std::unique_ptr<PassiveVehiclePhysics> full;
    V3 launchPosition={0,0,0},scale={1,1,1};
    float activationTimer=0,activationWorldTime=0,immersion=0;
    ProjectileObject observation(ObjectNode& object) const {
        return {identity,definition,&object,firingPlayer,objectId(),firingWeapon,activationWorldTime,damageTemplate,
                modProfile?modProfile->targetId:std::nullopt,modProfile?modProfile->impactProfile:std::string{},proximityTarget};
    }
    bool childSpawnersRegistered=false,persistentChildEffects=false;
    bool active=false,tracerFinished=false,ended=false,pooled=false,destroyPending=false,listed=false,stopAtDestruction=false;
};
VehicleProjectileWorld::VehicleProjectileWorld(const VehicleWeaponCatalog& c,const Terrain& t,const ContactMaterials& m,ParticleRandom* r,ObjectIdentityRegistry* ids):identities(ids),catalog(c),terrain(t),materials(m),sharedRandom(r){}
VehicleProjectileWorld::~VehicleProjectileWorld(){for(auto& e:entries){removeChildSpawners(*e);if(vehicles&&e->full)vehicles->remove(e->full->graph);}}
void VehicleProjectileWorld::configureWorld(VehicleStaticContacts* s,SoldierVehicleContacts* v){demand(entries.empty(),"Configure projectile world before activation");scenery=s;vehicles=v;}
ObjectNode& VehicleProjectileWorld::root(Entry& e){return e.full?e.full->graph.nodes.front()->object:e.pointRoot;}
M4 VehicleProjectileWorld::pose(const Entry& e)const{return e.full?e.full->graph.nodes.front()->object.worldTransform():e.pointRoot.world;}
V3 VehicleProjectileWorld::velocity(const Entry& e)const{return e.full?e.full->body.linear.velocity:e.pointBody.velocity;}
void VehicleProjectileWorld::childEffects(Entry& e,VehicleWeaponEvent::Kind kind){
    if(!event)return;
    const auto& children=e.definition->creationEffects;
    demand((e.identity&~(uint64_t(1)<<63))<(uint64_t(1)<<48)&&children.size()<4096,"Projectile effect identity exhausted");
    for(size_t n=0;n<children.size();++n){VehicleWeaponEvent v;v.kind=kind;
        v.owner=projectileChildEffectOwner(e.identity,n);v.pooledChild=e.persistentChildEffects;
        v.effect=kind==VehicleWeaponEvent::Kind::ProjectileStop?"":children[n].effect;
        v.world=originalMatrixMultiply(children[n].relative,pose(e));v.velocity=velocity(e);event(v);
    }
}
void VehicleProjectileWorld::removeChildSpawners(Entry& e){
    if(!e.childSpawnersRegistered)return;
    childSpawnersRemoved(e.identity);e.childSpawnersRegistered=false;
}
VehicleProjectileWorld::Entry& VehicleProjectileWorld::create(const VehicleProjectileDefinition& d,const M4& world,bool pooled){
    demand(!d.model.nodes.empty(),"Projectile model lacks a root");
    if(!d.model.spawnChildren.empty())demand(bool(childSpawnersCreated)&&bool(childSpawnersRemoved),
        "Projectile ObjectSpawner lacks the shared live factory");
    for(size_t i=1;i<d.model.nodes.size();++i)demand(d.model.nodes[i].soundScripts.empty()||
        (d.model.nodes[i].type=="engine"),"Projectile child sound transform is not connected");
    auto item=std::make_unique<Entry>();auto& e=*item;e.definition=&d;e.identity=nextIdentity++;
    e.pooled=pooled;e.ended=pooled;
    if(d.pointPhysics&&d.model.nodes.size()==1){
        e.pointRoot.world=world;e.pointRoot.flags=ObjectNode::rootFlag|ObjectNode::boundsDirty|(d.collisionPhysics?0x200:0);
        e.pointRoot.templateClass=0x9495;e.pointRoot.refreshGrid=[](ObjectNode&){};
        e.pointBody.position=world.columns[3].xyz;
        e.pointRoot.cachedBoundingRadius=.01f;
        // The AI initializer reads direct geometry radius on the same actual
        // point object; ordinary point response still uses its existing path.
        if(!d.model.nodes.front().mesh.empty()){
            const auto* mesh=&catalog.meshes.at(d.model.nodes.front().mesh);
            e.pointGeometry.radius=[mesh]{return mesh->bounds.originRadius();};
            e.pointRoot.geometry=&e.pointGeometry;
        }
    }else{
        e.model=d.model;e.model.world=world;e.model.spawnPlacement.reset();
        // Vehicle contact registration consumes the resolved mass. Projectile
        // templates inherit mass1 when their script does not override it.
        if(!e.model.nodes.front().properties.count("mass"))e.model.nodes.front().properties["mass"]=std::to_string(d.mass);
        e.full=std::make_unique<PassiveVehiclePhysics>(e.model,catalog.meshes,terrain,materials);
        if(d.pointPhysics)for(size_t i=1;i<e.full->graph.nodes.size();++i)
            demand(!e.full->graph.nodes[i]->hasResponse,"Point-root projectile child response component is not integrated");
        e.full->collisionGroups=d.collisionGroups;
        e.full->graph.nodes.front()->object.templateClass=0x9495;
        e.full->sharedScenery=scenery;
        e.full->soldierContacts=[this,p=&e](size_t node,float seconds){if(vehicles)vehicles->gatherVehicle(*p->full,node,seconds);};
        e.full->collisionOverride=[this,p=&e](size_t node,const ObjectContact& c,uint64_t other){
            auto& source=p->full->graph.nodes[node]->object;VehicleDynamics* target=nullptr;size_t targetNode=0;
            if(vehicles)if(auto resolved=vehicles->resolve(other)){target=resolved->first;targetNode=resolved->second;}
            PointProjectileHit hit;hit.target=other;hit.point=c.worldPoint;hit.normal=c.normal;hit.relativeVelocity=c.velocity;
            hit.sourcePosition=source.worldPosition();hit.targetPosition=target?target->graph.nodes[targetNode]->object.worldPosition():V3{0,0,0};
            hit.normalDistance=c.penetration;hit.targetMaterial=c.secondMaterial;hit.sourceMaterial=c.firstMaterial;
            return collision(*p,hit,target,targetNode,other!=0);
        };
    }
    if(identities){e.registered.object=&root(e);identities->constructIdentity(e.registered);e.registry=identities;}
    root(e).flags|=1;
    if(e.full&&vehicles&&!d.pointPhysics)vehicles->add(e.full->graph,e.full.get());
    if(!e.model.spawnChildren.empty()){
        childSpawnersCreated(e.identity,e.model,e.full->graph);e.childSpawnersRegistered=true;
    }
    // spawnMultipleObjects initializes each slot before registering it. The
    // attached emitter has its own update registration and persists across reset.
    e.persistentChildEffects=pooled&&!d.creationEffects.empty();
    if(e.persistentChildEffects)childEffects(e,VehicleWeaponEvent::Kind::ProjectileStart);
    entries.push_back(std::move(item));return e;
}
size_t VehicleProjectileWorld::prepareWeaponPool(uint64_t owner,const VehicleWeaponDefinition& weapon){
    // initProjectilePool0xe58b4..0xe58c8 returns before allocation for a
    // null resolved projectile, including ordinary sound-only FireArms.
    // BFV root-fired equipment creates a vehicle on the fire message.
    if(weapon.projectile.empty()||weapon.magazineType==3)return 0;
    auto found=catalog.projectiles.find(canonical(weapon.projectile));
    demand(found!=catalog.projectiles.end(),"Weapon pool projectile is unresolved");
    const auto& d=found->second;
    if(d.networkableInfo.empty())return 0;
    if(auto old=pools.find(owner);old!=pools.end()){
        demand(old->second.definition==&d,"Weapon identity reused for a different projectile pool");return old->second.slots.size();
    }
    demand(d.networkableRegistered,"Projectile pool lacks registered NetworkableInfo");
    const bool scout=weapon.magazineType==2&&d.pointPhysics&&!d.collisionPhysics&&d.damageType==3&&
        !d.onTimeEffect&&!d.collisionEffect&&!d.sticky&&d.gravityModifier==0&&d.drag==0&&
        d.lifetime.kind==ParticleDistribution::None&&!d.lifetime.signedValue;
    demand(scout||supportsLocalPooledProjectileBody(d),
        "Networked projectile requires a recovered body/scout component branch");
    demand(!scout||(d.model.nodes.size()==1&&d.creationEffects.empty()&&d.childEffects.empty()),
        "Pooled projectile child initialization is not recovered");
    size_t count=originalProjectilePoolSize(weapon,d,weapon.authoredName);
    Pool pool;pool.definition=&d;
    for(size_t i=0;i<count;++i)pool.slots.push_back(&create(d,matrix_identity_float4x4,true));
    pools.emplace(owner,std::move(pool));return count;
}
ObjectNode* VehicleProjectileWorld::nameTagTarget(const M4& camera,float range,const ObjectNode* observer,bool* unobstructed) {
    CollisionTraversalContext context;
    auto spotSort=segmentSort;
    return originalNameTagTarget(camera,range,terrain,context,[&](V3 start,V3 delta,GridSegmentResults& hits){
        if(scenery)scenery->pointSegmentQuad(start,delta,hits);
        if(vehicles)vehicles->pointSegmentQuad(start,delta,hits);
        if(scenery)scenery->pointSegmentBinary(start,delta,hits);
        if(vehicles)vehicles->pointSegmentBinary(start,delta,hits);
        sortGridSegmentResults(hits,(observer||unobstructed)?spotSort:segmentSort);
    },observer,unobstructed);
}
uint64_t VehicleProjectileWorld::placeScoutCamera(uint64_t owner,const VehicleWeaponDefinition& weapon,
    const std::function<M4()>& fireWorld,ObjectNode* ownerSoldier,int player,int team,double timer,double time,
    const ScoutCameraQueries* queries) {
    demand(weapon.magazineType==2&&bool(fireWorld)&&bool(detonation),"Scout placement requires original action/matrix/end-effect dispatch");
    auto found=pools.find(owner);demand(found!=pools.end()&&found->second.slots.size()==1,"Scout weapon pool is not initialized");
    auto& pool=found->second;const auto& d=*pool.definition;
    demand(d.name==canonical(weapon.projectile)&&d.pointPhysics&&!d.collisionPhysics&&d.damageType==3&&
        !d.onTimeEffect&&d.gravityModifier==0,"Unresolved scout projectile branch");
    // 0xebe10..0xebe70 ends the previous object before createProjectile.
    // Its pending .2s reset is subsequently canceled by same-slot reuse.
    if(pool.lastScout)for(auto& entry:entries)if(entry->identity==pool.lastScout){detonate(*entry);break;}
    VehicleWeaponShot shot;shot.projectile=d.name;shot.world=pose(*pool.slots.front());
    const uint64_t identity=spawn(d,shot,ownerSoldier,timer,time,owner,player);
    pool.lastScout=identity;auto& entry=*pool.slots.front();
    const M4 initial=fireWorld();entry.pointRoot.world=initial;
    entry.pointRoot.updatePoseFlags(0x00500020);entry.pointBody.position=initial.columns[3].xyz;
    ScoutCameraQueries live;
    if(!queries) {
        live.objects=[this](V3 start,V3 delta)->std::optional<V3> {
            GridSegmentResults candidates;
            if(scenery)scenery->pointSegmentQuad(start,delta,candidates);
            if(vehicles)vehicles->pointSegmentQuad(start,delta,candidates);
            if(scenery)scenery->pointSegmentBinary(start,delta,candidates);
            if(vehicles)vehicles->pointSegmentBinary(start,delta,candidates);
            sortGridSegmentResults(candidates,segmentSort);CollisionTraversalContext context;
            return originalScoutObjectIntersection(start,delta,candidates,context);
        };
        live.terrain=[this,origin=initial.columns[3].xyz](V3 start,V3 delta)->std::optional<V3> {
            auto hit=originalTerrainVectorRay(terrain,origin,start,delta);
            return hit?std::optional<V3>(hit->point):std::nullopt;
        };
        queries=&live;
    }
    if(auto placement=originalScoutCameraPlacement(initial,*queries)) {
        entry.pointRoot.world=placement->world;entry.pointRoot.updatePoseFlags(0x00500020);
        entry.pointBody.position=placement->world.columns[3].xyz;
        scoutCameras_.erase(std::remove_if(scoutCameras_.begin(),scoutCameras_.end(),
            [&](const auto& camera){return camera.identity==identity;}),scoutCameras_.end());
        scoutCameras_.insert(scoutCameras_.begin(),ScoutCamera{identity,player,team,*placement});
        if(scoutPlaced)scoutPlaced(scoutCameras_.front());
    }
    return identity;
}
std::vector<ScoutCamera> VehicleProjectileWorld::scoutCameras(double time) const{
    auto result=scoutCameras_;
    for(auto& camera:result)for(const auto& e:entries)if(e->identity==camera.identity){
        const auto& lifetime=e->definition->lifetime;
        demand(lifetime.kind==ParticleDistribution::None&&!lifetime.signedValue,"Random scout getTime sampling is not connected");
        camera.remainingSeconds=originalScoutCameraTime(lifetime.first,e->activationWorldTime,time);break;
    }
    return result;
}
std::optional<V3> VehicleProjectileWorld::objectPosition(uint64_t identity)const{
    for(const auto& e:entries)if(e->identity==identity&&e->active)return pose(*e).columns[3].xyz;
    return {};
}
void VehicleProjectileWorld::detonateWeaponPool(uint64_t owner){
    auto found=pools.find(owner);if(found==pools.end())return;
    // Destruction is deferred, so a blast may release the owner without
    // invalidating these slots during the original ordered walk.
    auto slots=found->second.slots;
    for(auto* e:slots)detonate(*e);
}
unsigned VehicleProjectileWorld::liveOwnedProjectiles(uint64_t owner) const{
    const auto pool=pools.find(owner);
    if(pool==pools.end())return 0;
    return unsigned(std::count_if(pool->second.slots.begin(),pool->second.slots.end(),[](const auto* e){return e->active&&!e->ended;}));
}
void VehicleProjectileWorld::queueEagleDetonation(uint64_t owner){
    const auto pool=pools.find(owner);
    if(pool==pools.end())return;
    for(auto* e:pool->second.slots)if(e->active&&!e->ended)post(*e,18.f/36.4f,0x16);
}
std::optional<VehicleProjectileWorld::ProjectileObject> VehicleProjectileWorld::projectileForRoot(const ObjectNode& object){
    for(auto& e:entries)if(e->active && &root(*e)==&object)return e->observation(root(*e));
    return {};
}
bool VehicleProjectileWorld::resetProjectile(uint64_t id){
    for(auto& e:entries)if(e->identity==id){bool active=e->active;reset(*e);return active;}
    return false;
}
std::vector<VehicleProjectileWorld::ProjectileObject> VehicleProjectileWorld::listedProjectiles(){
    std::vector<ProjectileObject> out;
    // Entries receive monotonically increasing IDs; erasure retains order.
    for(auto& e:entries)if(e->listed)out.push_back(e->observation(root(*e)));
    return out;
}
std::vector<V3> VehicleProjectileWorld::friendlyMinePositions(int team)const {
    std::vector<V3> out;
    if(team>0)for(const auto& e:entries)if(e->listed&&e->team==team&&e->definition->projectileType==1)
        out.push_back(root(*e).worldPosition());
    return out;
}
void VehicleProjectileWorld::releaseWeaponPool(uint64_t owner){
    auto found=pools.find(owner);if(found==pools.end())return;
    // 0xe5bdc..0xe5cc8 iterates all slots without an active test. Object
    // destroy0x7fc264 marks inactive and queues deletion0x1a4ee4. Retain the
    // actual entries until the ObjectManager destruction phase: it may occur inside their
    // own blast callback or while a response list still references the body.
    for(auto* e:found->second.slots){
        reset(*e);e->pooled=false;e->destroyPending=true;
        cancelMessages({e,0});pendingDestruction.push_back({{e,0},{}});
    }
    pools.erase(found);
}
void VehicleProjectileWorld::post(Entry& e,float delay,uint32_t kind){
    if(e.destroyPending)return; // postMessage skips isDestroyed objects.
    messages.push_back({&e,messageClock+delay,kind,nextMessage++,0,{}});
}
void VehicleProjectileWorld::scheduleObjectMessage(uint64_t owner,float delay,std::function<void()> callback){
    demand(std::isfinite(delay)&&delay>=0&&bool(callback),"Invalid object message");
    for(const auto& pending:pendingDestruction)if(!pending.target.entry&&pending.target.owner==owner)return;
    messages.push_back({nullptr,messageClock+delay,0,nextMessage++,owner,std::move(callback)});
}
void VehicleProjectileWorld::cancelObjectMessages(uint64_t owner){
    cancelMessages({nullptr,owner});
}
void VehicleProjectileWorld::cancelMessages(MessageTarget target){
    // removeAllMessagesTo0x1a799c keeps a unique target list and even clears
    // that list when no messages remain. Cancellation is a separate phase.
    if(messages.empty()){canceledMessages.clear();return;}
    for(const auto& old:canceledMessages)if(old.entry==target.entry&&old.owner==target.owner)return;
    canceledMessages.push_back(target);
}
void VehicleProjectileWorld::destroyMessages(){
    for(const auto& target:canceledMessages)
        messages.erase(std::remove_if(messages.begin(),messages.end(),[&](const auto& m){
            return m.entry==target.entry&&m.owner==target.owner;
        }),messages.end());
    canceledMessages.clear();
}
void VehicleProjectileWorld::deferObjectDestruction(uint64_t owner,std::function<void()> callback){
    demand(bool(callback),"Object destruction requires its destructor callback");
    for(const auto& old:pendingDestruction)if(!old.target.entry&&old.target.owner==owner)return;
    cancelMessages({nullptr,owner});pendingDestruction.push_back({{nullptr,owner},std::move(callback)});
}
void VehicleProjectileWorld::destroyObjects(){
    // ObjectManager0x1a4f34 swaps its queue before deleting, then recursively
    // drains objects queued by those destructors. Retain that batch ordering.
    while(!pendingDestruction.empty()){
        auto batch=std::move(pendingDestruction);pendingDestruction.clear();
        for(auto& item:batch){
            auto target=item.target;
            // Native lifetime safety: never leave an adapter callback or Entry
            // pointer after its backing object has actually been removed.
            messages.erase(std::remove_if(messages.begin(),messages.end(),[&](const auto& m){
                return m.entry==target.entry&&m.owner==target.owner;
            }),messages.end());
            canceledMessages.erase(std::remove_if(canceledMessages.begin(),canceledMessages.end(),[&](const auto& old){
                return old.entry==target.entry&&old.owner==target.owner;
            }),canceledMessages.end());
            if(auto* e=target.entry){
                removeChildSpawners(*e);
                if(e->stopAtDestruction)stopPresentation(*e);
                if(e->persistentChildEffects)childEffects(*e,VehicleWeaponEvent::Kind::ProjectileStop);
                if(e->full&&vehicles)vehicles->remove(e->full->graph);
                entries.erase(std::remove_if(entries.begin(),entries.end(),[&](const auto& value){return value.get()==e;}),entries.end());
            }else item.callback();
        }
    }
}
uint64_t VehicleProjectileWorld::spawn(const VehicleProjectileDefinition& d,const VehicleWeaponShot& shot,ObjectNode* ownerSoldier,double timer,std::optional<double> worldTime,std::optional<uint64_t> weaponOwner,std::optional<int> firingPlayer){
    demand(!shot.realized,"Projectile shot was already realized synchronously");
    (void)ownerSoldier; // Compatibility argument; never retain a soldier life.
    demand(std::isfinite(timer)&&std::isfinite(float(timer)),"Invalid projectile activation timer");
    demand(!d.sticky,"Sticky projectile lifecycle requires its original attachment path");
    if(d.onTimeEffect||d.explodeNearEnemyDistance>0)demand(bool(detonation),"Timed/proximity projectile lacks end-effect/blast dispatch");
    if(d.explodeNearEnemyDistance>0)demand(worldTime&&std::isfinite(*worldTime)&&std::isfinite(float(*worldTime)),"Proximity projectile lacks simulation world time");
    demand(sharedRandom||(d.lifetime.kind==ParticleDistribution::None&&!d.lifetime.signedValue),"Random projectile lifetime requires shared original RNG");
    Entry* selected=nullptr;
    if(!d.networkableInfo.empty()){
        demand(weaponOwner.has_value(),"Networkable projectile activation requires its weapon pool");
        auto p=pools.find(*weaponOwner);demand(p!=pools.end()&&p->second.definition==&d,"Projectile weapon pool is not initialized");
        auto& pool=p->second;selected=pool.slots[pool.next];pool.next=(pool.next+1)%pool.slots.size();reset(*selected);
    }else {
        selected=&create(d,shot.world,false);
        // Preserve the existing non-pooled effect launch contract. The new
        // retained-pool branch above uses its pre-fireBarrel object pose/state.
        if(selected->full){selected->full->body.linear.velocity=shot.velocity;selected->full->body.angular.velocity=d.pointPhysics?V3{0,0,0}:shot.angularVelocity;}
        else selected->pointBody.velocity=shot.velocity;
    }
    auto& e=*selected;uint64_t identity=e.identity;
    e.modProfile=modProjectileProfile?modProjectileProfile(d.name):std::nullopt;
    if(e.modProfile&&bindModLaunch&&firingPlayer)bindModLaunch(*e.modProfile,*firingPlayer,shot);
    const auto it=catalog.weapons.find(canonical(shot.weapon));
    e.firingWeapon=it==catalog.weapons.end()?nullptr:&it->second;
    e.damageTemplate=shot.damageTemplate.empty()&&e.firingWeapon?e.firingWeapon->authoredName:shot.damageTemplate;
    e.team=d.addToProjectileList&&firingPlayer&&firingTeam?firingTeam(*firingPlayer):0;
    e.firingPlayer=firingPlayer;activate(e,shot.velocity,timer,worldTime.value_or(0));
    // createProjectile activates before fireBarrel sets pose and speeds.
    // These setters do not clear angular acceleration, contact state or Armor.
    e.launchPosition=shot.world.columns[3].xyz;
    root(e).world=shot.world;root(e).updatePoseFlags(0x00500020);
    if(e.full){e.full->body.linear.position=e.launchPosition;e.full->body.linear.velocity=shot.velocity;
        e.full->body.linear.acceleration={0,0,0};e.full->body.angular.velocity=d.pointPhysics?V3{0,0,0}:shot.angularVelocity;}
    else{e.pointBody.position=e.launchPosition;e.pointBody.velocity=shot.velocity;e.pointBody.acceleration={0,0,0};}
    using HandRound=VehicleProjectileDefinition::EagleHandRound;
    if(d.eagleHand!=HandRound::Ordinary){
        e.eagleBirth=eagleTotalTicks;
        if(d.eagleHand==HandRound::Flame){
            if(eagleHandEmitter)eagleHandEmitter(e.observation(root(e)),eagleTotalTicks,e.launchPosition,shot.velocity/3.64f);
            if(eagleTotalTicks&1)e.eagleBallistic=std::make_unique<ce::AirProjectile>(shot.world,shot.velocity,.1f,false,.28f,true);
            else root(e).flags&=~0x200u; // No FireColl project on even source ticks.
        }
    }else if(d.eagleWeapon){
        e.eagleSource=weaponOwner;
        const bool bomb=d.eagleWeapon->bomb();
        if(d.eagleWeapon->kind==EagleMountKind::Flame){
            demand(!e.full&&d.invisible,"CE flame collision needs a hidden point");
            e.eagleBallistic=std::make_unique<ce::AirProjectile>(shot.world,shot.velocity,.1f,false,.28f,true);
        }else if(d.eagleWeapon->explosive()){
            demand(!e.full&&!d.model.nodes.front().mesh.empty(),"Imported ballistic requires a single mesh");
            const auto& mesh=catalog.meshes.at(d.model.nodes.front().mesh);
            float radius=0;
            for(const auto& part:mesh.parts)for(const auto& v:part.vertices)radius=std::max(radius,simd_length(v.position));
            e.eagleBallistic=std::make_unique<ce::AirProjectile>(shot.world,shot.velocity,radius,bomb,d.gravityModifier);
        }else e.eagleTracerHiddenTicks=2; // CE 44efd0 first draws at creation tick + 2.
    }
    if(aiFired)aiFired(e.observation(root(e)));
    return identity;
}
void VehicleProjectileWorld::activate(Entry& e,V3 effectVelocity,double timer,double worldTime){
    const auto& d=*e.definition;const auto identity=e.identity;
    e.activationTimer=float(timer);e.activationWorldTime=float(worldTime);
    e.active=true;e.ended=false;root(e).flags&=~1u;
    auto activationWorld=pose(e);
    childEffects(e,e.persistentChildEffects?VehicleWeaponEvent::Kind::ProjectileMove:VehicleWeaponEvent::Kind::ProjectileStart);
    // SoundObject::play precedes createStartEffect. Empty patch selection means
    // all authored script patches, preserving SoundObject's play-all call.
    if(soundEvent)for(const auto& script:d.model.nodes.front().soundScripts){GameplaySoundEvent s;
        s.owner=identity;s.performance=script;s.position=activationWorld.columns[3].xyz;s.pose=activationWorld;soundEvent(s);}
    if(event){VehicleWeaponEvent v;v.kind=VehicleWeaponEvent::Kind::ProjectileStart;v.owner=identity;
        v.effect=d.startEffect;v.world=activationWorld;v.velocity=effectVelocity;event(v);}
    // Activation samples the global ref2::Rand after synchronous sound/start
    // effects. It is separate from libc rand used by sound and animation.
    auto lifetime=(sharedRandom?*sharedRandom:constantRandom).sample(d.lifetime);
    if(e.modProfile)lifetime*=e.modProfile->lifetimeScale;
    post(e,lifetime,0x16);
    if(d.tracerScale>0){e.scale={1,1,1};e.tracerFinished=false;} // activate0x15b7a0..0x15b808.
    e.listed=d.addToProjectileList; // activate0x15b85c, after start effects/TTL.
}
std::optional<VehicleProjectileWorld::AiInitialization> VehicleProjectileWorld::initializeAiWeaponProjectile(
    const VehicleWeaponDefinition& weapon,double timer,double worldTime){
    if(weapon.projectile.empty())return {};
    const auto found=catalog.projectiles.find(canonical(weapon.projectile));
    demand(found!=catalog.projectiles.end(),"AI weapon projectile template is not admitted");const auto& d=found->second;
    demand(std::isfinite(float(timer))&&std::isfinite(float(worldTime)),"AI projectile initialization requires finite original clocks");
    // WeaponFireArm::init samples the initialized composite before any physics step.
    // Full-body projectiles construct attached Wings and Engines in the same
    // shared component graph as actual firing; its complete bounds walk reads
    // those real nodes before any normal/physics update.
    // Point roots retain their Engine/Wing hierarchy too; omitted effects need independent bounds proof.
    // A torpedo's FloatingBundles are the same shapeless nodes of that graph, as
    // supportsLocalPooledProjectileBody already takes them: each one counts by its distance.
    demand(!d.model.nodes.empty(),"AI projectile has no root");
    for(size_t n=1;n<d.model.nodes.size();++n){
        const auto& part=d.model.nodes[n];
        demand(part.parent==0&&(part.type=="wing"||part.type=="engine"||part.type=="floatingbundle")&&part.mesh.empty()&&
            (part.soundScripts.empty()||part.type=="engine"),
            "AI projectile requires unsupported child initialization");
    }
    if(!d.childEffects.empty()||!d.creationEffects.empty()){
        // WeaponFireArm::init uses ordinary Projectile init/activate/destroy.
        // Flat visual branches use the owned effect-event path and contribute
        // their separately resolved initial radius to the AI sample below.
        if(!d.aiVisualChildRadius)throw std::runtime_error("AI projectile "+d.name+" visual child bounds/lifecycle are not admitted");
        demand(bool(event),"AI projectile visual children require an effect event handler");
    }
    // ProjectileTemplate enables mobile physics by default (0x15cfbc).
    // An explicit static override would construct StaticPhysicsNode and use
    // its fixed mass getter, not this retained point/full mobile body.
    const auto& properties=d.model.nodes.front().properties;
    demand(!properties.count("hasmobilephysics")||d.model.nodes.front().scalar("hasmobilephysics")!=0,
        "AI temporary projectile static physics-node construction is not admitted");
    demand(sharedRandom||(d.lifetime.kind==ParticleDistribution::None&&!d.lifetime.signedValue),"AI projectile initialization requires shared original TTL RNG");
    auto& e=create(d,matrix_identity_float4x4,false);activate(e,{0,0,0},timer,worldTime);
    auto& object=root(e);object.updateFlags(ObjectNode::boundsDirty);
    AiInitialization out;out.identity=e.identity;out.mass=e.full?e.full->parameters.mass:d.mass;
    CollisionTraversalContext context;out.boundingRadius=object.boundingRadius(context);
    if(d.aiVisualChildRadius)out.boundingRadius=std::max(out.boundingRadius,*d.aiVisualChildRadius);
    out.drag=d.drag;out.gravityModifier=d.gravityModifier;out.material=d.material;
    // Projectile::destroy0x15b9c0 -> BObject::destroy0x7fc264 disables and
    // queues, rather than resetProjectile's immediate SoundObject::stop.
    e.listed=false;e.ended=true;e.active=false;e.destroyPending=true;e.stopAtDestruction=true;
    object.flags|=1;object.destroyed=true;cancelMessages({&e,0});pendingDestruction.push_back({{&e,0},{}});
    return out;
}
void VehicleProjectileWorld::detonate(Entry& e){
    if(!e.active||e.ended)return;
    e.ended=true;detonation(e.identity,*e.definition,root(e));e.proximityTarget=nullptr;
    e.listed=false; // 0x15bab4: startEndEffect precedes map removal.
    if(e.pooled)post(e,.20000000298023224f,0x18);else reset(e);
    if(aiTimeout)aiTimeout(e.observation(root(e)));
}
void VehicleProjectileWorld::reset(Entry& e){
    if(!e.active)return;
    e.listed=false; // resetProjectile0x15bb9c precedes disabled flags/sound.
    stopPresentation(e);
    e.active=false;e.ended=true;root(e).flags|=1;
    if(aiTimeout)aiTimeout(e.observation(root(e)));
    if(e.pooled)cancelMessages({&e,0});
    else messages.erase(std::remove_if(messages.begin(),messages.end(),[&](const auto& m){return m.entry==&e;}),messages.end());
    // Projectile reset/destroy removes damageType3 from Game's scout list;
    // ordinary detonation alone does not remove it before the reset phase.
    if(e.definition->damageType==3){
        const size_t prior=scoutCameras_.size();
        scoutCameras_.erase(std::remove_if(scoutCameras_.begin(),scoutCameras_.end(),
            [&](const auto& camera){return camera.identity==e.identity;}),scoutCameras_.end());
        if(prior!=scoutCameras_.size()&&scoutRemoved)scoutRemoved(e.identity);
    }
    // resetProjectile clears only Armor's collision ring; last material,
    // water cache, physical state and transform survive pool reuse.
    if(e.pooled&&e.full)if(auto* armor=e.full->armorFor(0))armor->collisions={};
}
void VehicleProjectileWorld::stopPresentation(Entry& e){
    auto world=pose(e);
    if(soundEvent)for(const auto& script:e.definition->model.nodes.front().soundScripts){GameplaySoundEvent s;
        s.owner=e.identity;s.performance=script;s.position=world.columns[3].xyz;s.pose=world;s.stop=true;soundEvent(s);}
    if(event){VehicleWeaponEvent v;v.kind=VehicleWeaponEvent::Kind::ProjectileStop;v.owner=e.identity;v.world=world;v.velocity=velocity(e);event(v);}
    if(!e.persistentChildEffects)childEffects(e,VehicleWeaponEvent::Kind::ProjectileStop);
    e.stopAtDestruction=false;
}
std::optional<int> VehicleProjectileWorld::endEffectMaterial(uint64_t id){
    for(auto& e:entries)if(e->identity==id){
        if(!e->definition->useMMOnEndEffect||!e->full)return {};
        auto* armor=e->full->armorFor(0);if(!armor)return {};
        const auto position=pose(*e).columns[3].xyz;
        if(!armor->collisionWithWater&&position.y<terrain.waterLevelAt(position))armor->collisionWithWater=true;
        return armor->collisionWithWater?1:armor->lastHitMaterial;
    }
    throw std::runtime_error("Unknown projectile end-effect identity");
}
bool VehicleProjectileWorld::collision(Entry& e,const PointProjectileHit& raw,VehicleDynamics* target,size_t targetNode,bool objectHit,bool soldier,bool immune){
    auto action=originalProjectileCollision(*e.definition,e.active&&!e.ended,objectHit,soldier,immune,int(raw.targetMaterial));
    if(action.notify){auto hit=raw;
        // Projectile::handleCollision 0x15c3d8..0x15c414 replaces incoming
        // material with template +0xc0 unless it equals -1.
        if(e.definition->material!=-1)hit.sourceMaterial=uint32_t(e.definition->material);
        bool notify=hit.sourceMaterial!=37&&hit.targetMaterial!=37;
        if(target&&target->graph.nodes[targetNode]->object.templateClass==0x9495)notify=false;
        ArmorState* ownArmor=notify&&e.full?e.full->armorFor(0):nullptr;
        if(ownArmor){
            auto* armor=ownArmor;
            if(!armor->destroyed)armor->lastHitMaterial=int(hit.targetMaterial);
            if(armor->collisions.contains(hit.target))notify=false;
        }
        if(notify&&impact)impact(e.identity,*e.definition,e.launchPosition,root(e),hit,target,targetNode,objectHit);
        if(notify&&ownArmor)ownArmor->collisions.add(hit.target);
    }
    if(action.reset)reset(e);
    return action.continueResponse;
}
namespace {
void followGameEngines(ObjectNode& gameObject,PositionalPhysics& motion,VehicleRotation* angular,
                       const ModProjectileProfile& profile,const std::vector<ModRunningEngine>& engines){
    // BFV 0x687212 and the game Engine list at 0x6f6a90. Eligibility comes
    // from the running engine component. The followed point belongs to that
    // component's hierarchy root. The extension can additionally filter by
    // the firing team and the game identity acquired at launch.
    if(engines.empty())return;
    const V3 position=gameObject.worldPosition(),speed=motion.velocity;
    const float length=simd_length(speed);
    if(!(length>0))return;
    const V3 forward=speed/length;
    const ModRunningEngine* selected=nullptr;float best=0;
    for(const auto& engine:engines){
        if(!engine.component||(profile.aircraftOnly&&!engine.aircraftTarget)||&engine.component->root()==&gameObject)continue;
        if(profile.shooterRoot&&engine.rootId==profile.shooterRoot)continue;
        if(profile.hostileOnly&&(!profile.shooterTeam||!engine.team||engine.team==profile.shooterTeam))continue;
        if(profile.lockedActor||profile.targetId){
            if(profile.targetId&&engine.rootId==profile.targetId){selected=&engine;break;}
            continue;
        }
        auto offset=engine.component->worldPosition()-position;
        const float distance=simd_length(offset);
        if(!(distance>0))continue;
        const float alignment=std::clamp(simd_dot(offset/distance,forward),0.f,1.f);
        const float score=alignment*10.f/(distance*distance);
        if(score>best){selected=&engine;best=score;}
    }
    if(!selected)return;
    const V3 aim=selected->component->root().worldPosition()-position;
    const float range=simd_length(aim);if(!(range>0))return;
    const V3 toward=aim/range;
    const V3 side=toward-forward*simd_dot(forward,toward);
    const float span=simd_length(side);if(!(span>0))return;
    const float setting=selected->usesAirSetting?profile.air:profile.ground;
    const V3 move=(side/span)*setting;
    // BFV 0x6873ed pushes the normalized direction verbatim. The full-body
    // callback subtracts its own center at 0x682183..6821ac, as the native
    // body adapter does. Subtracting the object's map position here made
    // otherwise identical game objects rotate differently across the level.
    // The opt-in point-body behavior (BFV 0x6f2c40) only changes motion.
    // A mod can use it with a full DC model and keep the original wing/engine.
    if(angular&&!profile.linearOnly)angular->addAcceleration(motion,forward,move);
    else motion.acceleration+=move;
}
}
void VehicleProjectileWorld::updateModControlledPco(VehicleDynamics& vehicle,const ModProjectileProfile& profile,
                                                const std::vector<ModRunningEngine>& engines){
    followGameEngines(vehicle.graph.nodes.front()->object,vehicle.body.linear,&vehicle.body.angular,profile,engines);
}
void VehicleProjectileWorld::updateNormal(float seconds,double timer,std::optional<double> worldTime){
    demand(seconds==1.f/30&&std::isfinite(timer),"Projectile world requires original 30 Hz normal update");
    // ObjectManager ordinary object iteration precedes its message clock.
    std::optional<std::vector<ModRunningEngine>> engines;
    for(auto& p:entries)if(p->active&&!p->ended){auto& e=*p;
        // Projectile::handleUpdate does not call SimpleObject::handleUpdate
        // (the latter owns Armor::update via vtable+90). In particular, do not
        // age this object's collision ring as if it were an ordinary vehicle.
        if(e.full)e.full->input(false,0,0);
        if(e.modProfile&&(!e.modProfile->lockedActor||e.modProfile->targetId)&&modRunningEngines){
            if(!engines)engines=modRunningEngines();
            followGameEngines(root(e),e.full?e.full->body.linear:e.pointBody,
                e.full&&!e.definition->pointPhysics?&e.full->body.angular:nullptr,*e.modProfile,*engines);
        }
        if(e.definition->tracerScale>0&&!e.tracerFinished){auto scale=originalProjectileTracerScale(*e.definition,velocity(e),timer,e.activationTimer);e.scale=scale.scale;e.tracerFinished=scale.finished;}
        if(e.definition->explodeNearEnemyDistance>0){
            demand(worldTime&&std::isfinite(*worldTime),"Proximity update lacks simulation world time");
            if(auto request=originalProjectileProximityRequest(*e.definition,pose(e).columns[3].xyz,*worldTime,e.activationWorldTime,0,e.ended)){
                // Full PhysicsNode getUnderWater reads the retained +8c
                // written by the previous terrain response, not a fresh
                // origin-vs-water comparison in this ordinary update.
                const float immersion=e.definition->pointPhysics?e.immersion:e.full->parameters.immersion;
                auto accepts=[&](const VehicleProjectileProximityTarget& target){return originalProjectileProximityTarget(*e.definition,pose(e).columns[3].xyz,e.definition->mass,immersion,target);};
                bool hit=false;
                if(proximityCandidates){for(const auto& target:proximityCandidates(*request))if(accepts(target)){hit=true;break;}}
                else if(vehicles)hit=vehicles->anyRootCandidate(*request,[&](VehicleDynamics& target){
                    auto& node=*target.graph.nodes.front();VehicleProjectileProximityTarget candidate;
                    candidate.flags=node.object.flags;candidate.hasArmor=target.armorFor(0)!=nullptr;
                    // Every registered VehicleDynamics root owns either its
                    // ordinary PhysicsNode or original StaticPhysicsNode.
                    candidate.hasPhysics=true;candidate.position=node.object.worldPosition();
                    // StaticPhysicsNode's actual getters: mass1e12f, speed0.
                    candidate.mass=node.mobile?target.parameters.mass:1e12f;
                    candidate.velocity=node.mobile?target.body.linear.velocity:V3{0,0,0};
                    if(!accepts(candidate))return false;
                    if(e.modProfile&&!e.modProfile->impactProfile.empty())e.proximityTarget=&target;
                    return true;
                });
                if(hit)detonate(e);
            }
        }
    }
    // ObjectManager::updateObjects0x1a2480..0x1a24a8 calls destroyMessages,
    // destroyObjects (vtable+60), then checkMessages. Objects destroyed by a
    // message callback below survive, inactive, until the following phase.
    destroyMessages();destroyObjects();
    messageClock+=seconds;
    // postMessage0x1a781c inserts after existing equal deadlines; checkMessages
    // consumes the sorted front. Creation order alone is wrong for mixed TTLs.
    for(;;){
        auto due=std::min_element(messages.begin(),messages.end(),[](const auto& a,const auto& b){return a.deadline<b.deadline||(a.deadline==b.deadline&&a.order<b.order);});
        if(due==messages.end()||due->deadline>messageClock)break;
        auto message=std::move(*due);messages.erase(due);auto* e=message.entry;
        if(!e){message.callback();continue;}
        switch(originalProjectileMessage(*e->definition,message.kind,e->ended)){
            case VehicleProjectileMessageAction::Reset:reset(*e);break;
            case VehicleProjectileMessageAction::Detonate:detonate(*e);break;
            case VehicleProjectileMessageAction::None:break;
        }
    }
}
void VehicleProjectileWorld::integrate(){
    // CE 36.4 Hz advances exactly 91 source ticks per 75 host frames.
    eagleTickFraction+=91;
    const unsigned eagleTicks=eagleTickFraction/75;
    eagleTickFraction%=75;
    struct GasEmission {ProjectileObject shot;uint64_t tick;V3 position,direction;};
    std::vector<GasEmission> emissions;
    // Physics managers insert newly registered objects at the head.
    for(auto p=entries.rbegin();p!=entries.rend();++p)if((*p)->active){auto& e=**p;
        e.eagleTracerHiddenTicks-=std::min(e.eagleTracerHiddenTicks,eagleTicks);
        if(e.eagleBallistic){
            const auto* vehicle=e.eagleSource&&importedWeaponVehicle?importedWeaponVehicle(*e.eagleSource):nullptr;
            const auto* pilot=dynamic_cast<const PassiveVehiclePhysics*>(vehicle);
            const V3 axes=pilot?pilot->importedBombAngularInput():V3{0,0,0};
            e.eagleBallistic->advance(eagleTicks,axes,[&](unsigned tick,V3 p,V3 speed){
                if(!e.ended&&importedRocketSmoke&&e.definition->eagleWeapon&&e.definition->eagleWeapon->kind!=EagleMountKind::TankGun&&
                   e.definition->eagleWeapon->kind!=EagleMountKind::ShipGun)
                    importedRocketSmoke(tick,p,speed);
            });
            const auto pose=e.eagleBallistic->world();
            e.pointBody.position=pose.columns[3].xyz;e.pointBody.velocity=e.eagleBallistic->velocity();
            e.pointRoot.setRootAbsoluteTransformation(pose);
        }else if(e.full){e.full->parameters.wind=wind;if(e.definition->pointPhysics)e.full->parameters.immersion=e.immersion;e.full->integrate(false);}
        else{CollisionTraversalContext context;
            originalPointPhysicsStep(e.pointBody,1.f/30,-14.729999542236328f,e.definition->gravityModifier,
                wind,e.definition->drag,e.definition->mass,e.pointRoot.boundingRadius(context),e.immersion);
            e.pointRoot.setPhysicsPosition(e.pointBody.position);}
        if(e.definition->eagleHand==VehicleProjectileDefinition::EagleHandRound::Gas&&eagleHandEmitter&&!e.ended){
            const auto matrix=pose(e);
            for(unsigned i=1;i<=eagleTicks;++i){
                const auto tick=eagleTotalTicks+i;
                if(tick-e.eagleBirth>36&&tick-e.eagleBirth<163)
                    emissions.push_back({e.observation(root(e)),tick,matrix.columns[3].xyz,matrix.columns[2].xyz});
            }
        }
    }
    eagleTotalTicks+=eagleTicks;
    // A lethal exposure can release a soldier's equipment and register new
    // world objects. Dispatch after the projectile iterator is finished.
    for(const auto& e:emissions)eagleHandEmitter(e.shot,e.tick,e.position,e.direction);
}
void VehicleProjectileWorld::gatherPoints(){
    // ResponsePhysicsManager0x3eb44..0x3eb60 uses the live object flag,
    // not merely the existence of the PointResponsePhysics component.
    for(auto& p:entries)if(p->active&&p->definition->pointPhysics&&(root(*p).flags&0x200)){auto& e=*p;
            auto& sourceObject=root(e);const auto position=sourceObject.worldPosition();
            PointProjectileFrame frame{position,position,e.eagleBallistic?e.eagleBallistic->sweepVelocity:velocity(e),1.f/30};
            ObjectNode* controlled=e.firingPlayer&&controlledObjectForPlayer?controlledObjectForPlayer(*e.firingPlayer):nullptr;
            if(pointCandidates)pointCandidates(frame,sourceObject,controlled,e.definition->collisionGroups,e.contacts);
            else if(scenery||vehicles){
                auto request=collisionCandidateRequest(frame.position,0,frame.velocity,frame.seconds,true);GridSegmentResults candidates;
                if(scenery)scenery->pointSegmentQuad(request->origin,request->direction,candidates);
                if(vehicles)vehicles->pointSegmentQuad(request->origin,request->direction,candidates);
                if(scenery)scenery->pointSegmentBinary(request->origin,request->direction,candidates);
                if(vehicles)vehicles->pointSegmentBinary(request->origin,request->direction,candidates);
                sortGridSegmentResults(candidates,segmentSort);CollisionTraversalContext context;
                const auto* parent=e.eagleSource&&importedWeaponVehicle?importedWeaponVehicle(*e.eagleSource):nullptr;
                for(const auto& candidate:candidates){auto* object=candidate.object->owner;
                    // CE 466802 and 46698a omit pairs in the same project.
                    // A launcher can be inside its own hull or between its wings.
                    if(parent&&&object->root()==&parent->graph.nodes.front()->object)continue;
                    if(!acceptsCollisionCandidateFlags(object->flags)||!objectQueryGeometry(*object,context))continue;
                    if(scenery&&scenery->considerPointCandidate(*candidate.object,frame,sourceObject,e.definition->collisionGroups,e.contacts))continue;
                    demand(vehicles&&vehicles->considerPointCandidate(*candidate.object,frame,sourceObject,controlled,e.definition->collisionGroups,e.contacts),"Unknown point projectile collision candidate");
                }
            }
            if(auto immersion=e.contacts.considerTerrain(frame,terrain,e.definition->collisionGroups))e.immersion=*immersion;
    }
}
void VehicleProjectileWorld::gatherBodies(){
    for(auto& e:entries)if(e->active&&e->full&&!e->definition->pointPhysics){if(scenery)scenery->beginVehicle();if(vehicles)vehicles->beginVehicle(*e->full);e->full->gatherWorld();}
}
std::vector<VehicleDynamics*> VehicleProjectileWorld::activeResponseBodies()const{
    std::vector<VehicleDynamics*> out;for(const auto& e:entries)
        if(e->active&&e->full&&!e->definition->pointPhysics&&(e->full->graph.nodes.front()->object.flags&0x201)==0x200)out.push_back(e->full.get());
    return out;
}
void VehicleProjectileWorld::solvePoints(){
    for(auto& p:entries)if(p->definition->pointPhysics&&p->active&&(root(*p).flags&0x200)){auto& e=*p;
        if(auto hit=e.contacts.take()){VehicleDynamics* target=nullptr;size_t node=0;
            if(vehicles)if(auto resolved=vehicles->resolve(hit->target)){target=resolved->first;node=resolved->second;}
            collision(e,*hit,target,node,hit->target!=0);}
    }
}
void VehicleProjectileWorld::solveBodies(){for(auto& e:entries)if(e->active&&e->full&&!e->definition->pointPhysics)e->full->solveWorld();}
void VehicleProjectileWorld::gatherWorld(){gatherPoints();gatherBodies();}
void VehicleProjectileWorld::solveWorld(){solvePoints();solveBodies();}
void VehicleProjectileWorld::finishFrame(){
    for(auto& p:entries)if(p->active){auto& e=*p;if(e.full)e.full->finishFrame();
        if(event){VehicleWeaponEvent v;v.kind=VehicleWeaponEvent::Kind::ProjectileMove;v.owner=e.identity;v.world=pose(e);v.velocity=velocity(e);event(v);}
        childEffects(e,VehicleWeaponEvent::Kind::ProjectileMove);}
    for(auto& e:entries)if(!e->active&&!e->pooled&&!e->destroyPending){
        removeChildSpawners(*e);if(e->full&&vehicles)vehicles->remove(e->full->graph);
    }
    entries.erase(std::remove_if(entries.begin(),entries.end(),[](const auto& e){return !e->active&&!e->pooled&&!e->destroyPending;}),entries.end());
}
void VehicleProjectileWorld::clear(){for(auto& e:entries){removeChildSpawners(*e);if(e->stopAtDestruction)stopPresentation(*e);reset(*e);if(e->persistentChildEffects)childEffects(*e,VehicleWeaponEvent::Kind::ProjectileStop);if(vehicles&&e->full)vehicles->remove(e->full->graph);}messages.clear();canceledMessages.clear();pendingDestruction.clear();pools.clear();entries.clear();scoutCameras_.clear();}
size_t VehicleProjectileWorld::activeCount()const{return size_t(std::count_if(entries.begin(),entries.end(),[](const auto& e){return e->active;}));}
std::vector<VehicleProjectileVisual> VehicleProjectileWorld::visuals(bool inFlightOnly)const{
    std::vector<VehicleProjectileVisual> out;
    for(auto& e:entries)if(e->active&&(inFlightOnly?!e->ended:!e->definition->invisible&&!e->eagleTracerHiddenTicks))out.push_back({e->identity,e->definition->name,pose(*e),e->scale});
    return out;
}
std::vector<VehicleProjectileWorld::EngineSound> VehicleProjectileWorld::engineSounds()const{
    std::vector<EngineSound> out;
    for(const auto& e:entries)if(e->active&&e->full)for(size_t i=0;i<e->model.nodes.size();++i){
        const auto& node=e->model.nodes[i];if(node.type!="engine"||node.soundScripts.empty())continue;
        auto state=e->full->engineState(i);auto world=e->full->graph.nodes[i]->object.worldTransform();
        out.push_back({e->identity,i,&node,{state.running,state.rpm,world.columns[3].xyz,e->full->body.linear.velocity,world,false}});
    }
    return out;
}
}
