// SPDX-License-Identifier: GPL-3.0-or-later
#include "soldier_vehicle_contacts.hpp"
#include "soldier_object.hpp"
#include "object_line_query.hpp"
#include "soldier_template_geometry.hpp"
#include <algorithm>
#include <cmath>
#pragma STDC FP_CONTRACT OFF
namespace bf {
namespace {
void separateSoldiers(RootSoldierFrame& first,RootSoldierFrame& second){
    const auto shifts=soldierPairSeparation({first.object.worldPosition(),first.physics.velocity,bool(first.object.parent)},
        {second.object.worldPosition(),second.physics.velocity,bool(second.object.parent)});
    auto move=[](RootSoldierFrame& actor,const std::optional<V3>& delta){
        if(!delta)return;
        actor.object.setPhysicsPosition(actor.object.worldPosition()+*delta);
        actor.physics.position=actor.object.worldPosition();
    };
    move(first,shifts.first);move(second,shifts.second);
}
}
SoldierVehicleContacts::SoldierVehicleContacts(float size,const ContactMaterials& m):materials(m),
    vehicles(V3{size*.5f,0,size*.5f},32,size*2),soldiers(V3{size*.5f,0,size*.5f},32,size*2) {}
std::vector<VehicleDynamics*> SoldierVehicleContacts::registeredBodies()const{
    std::vector<VehicleDynamics*> out;out.reserve(targets.size());
    for(const auto& target:targets)if(target->live)out.push_back(target->live);return out;
}
void SoldierVehicleContacts::add(VehicleCollisionGraph& graph,VehicleDynamics* live) {addTarget(graph,live,false);}
void SoldierVehicleContacts::addInitialStatic(VehicleCollisionGraph& graph) {
    demand(std::all_of(graph.nodes.begin(),graph.nodes.end(),[](const auto& n){return !n->mobile;}),"Initial static graph has mobile physics");
    addTarget(graph,nullptr,true);
}
void SoldierVehicleContacts::addPlaced(VehicleCollisionGraph& graph,const VehicleRootPhysics& body){
    addTarget(graph,nullptr,false,&body);
}
void SoldierVehicleContacts::addTarget(VehicleCollisionGraph& graph,VehicleDynamics* live,bool initial,const VehicleRootPhysics* placed) {
    if(!graph.nodes.front()->hasResponse||!(graph.nodes.front()->object.flags&0x200))return;
    // Mobile masses must be authored. Immobile artillery uses StaticResponse,
    // hence no mass division or fabricated default mass is required.
    auto& root=*graph.nodes.front();float mass=0;
    if(root.mobile)mass=graph.model.nodes.front().scalar("mass");
    auto t=std::make_unique<Target>();t->graph=&graph;t->live=live;t->placedBody=placed;t->mass=mass;
    t->order=graph.responseOrder();t->checked.resize(graph.nodes.size());t->ladders.resize(graph.nodes.size());
    for(size_t i=0;i<graph.nodes.size();++i){
        const auto& definition=graph.model.nodes[i];
        if(!(definition.collisionGroups&4))continue;
        // Group membership alone is not a collision. Original response
        // eligibility0x3a17c/0x40778 rejects cleared collision flag0x200;
        // BFSoldier0xdea68 also requires the actual response interface.
        // Authored noncolliding visual ladders never reach that callback.
        if(!(graph.nodes[i]->object.flags&0x200)||!graph.nodes[i]->hasResponse)continue;
        auto* mesh=graph.geometryMesh(i);
        demand(mesh,"Collidable vehicle ladder requires its original geometry");
        // Same scaled StandardMesh box returned to original ladder queries;
        // the live rigid object transformation remains independent of scale.
        auto ladder=std::make_shared<SoldierLadderGeometry>();
        ladder->bounds={mesh->bounds.minimum*definition.meshScale,mesh->bounds.maximum*definition.meshScale};
        ladder->world=graph.nodes[i]->object.worldTransform();
        ladder->queryWorld=[&graph,i]{return graph.nodes[i]->object.worldTransform();};
        ladder->queryAvailable=[&graph,i,live]{return (!live||!live->removed())&&!(graph.nodes[i]->object.flags&1);};
        t->ladders[i]=std::move(ladder);
    }
    t->owner=&root.object;t->radius=[&graph]{return graph.nodes.front()->object.boundingRadius(graph.context);};
    t->initialStatic=initial;
    if(initial){t->binaryHandle=initialStatic.create(*t,root.object.worldPosition(),t->radius());optimizeInitialStatic=true;}
    else t->handle=vehicles.create(*t,root.object.worldPosition(),t->radius());
    targets.push_back(std::move(t));
}
void SoldierVehicleContacts::beginFrame(SoldierPreview& soldier,const std::vector<SoldierPreview*>& retained,const std::vector<SoldierPreview*>* orderedCohort) {
    std::vector<SoldierPreview*> active=retained;active.push_back(&soldier);
    if(orderedCohort){
        // Validate before changing the frame stamp or any culler. Never map
        // private scene-count IDs, player IDs or Information handles to IDs.
        demand(orderedCohort->size()==active.size(),"Shared soldier grid membership differs from the world cohort");
        std::optional<uint32_t> previous;
        for(auto* actor:*orderedCohort){
            demand(actor&&actor->worldGridObjectId(),"Shared soldier culler lacks a supplied world object ID");
            const auto id=*actor->worldGridObjectId();
            demand(!previous||*previous<id,"Shared soldier culler IDs are not uniquely ordered");previous=id;
            demand(std::count(active.begin(),active.end(),actor)==1,"Shared soldier culler membership is missing or duplicated");
        }
        active=*orderedCohort;
    }
    updateFrameGrids(&soldier,active);
}
void SoldierVehicleContacts::beginServerFrame(const std::vector<SoldierPreview*>& actors,
        const std::vector<SoldierPreview*>& projectileOnly){
    if(projectileOnly.empty()){updateFrameGrids(nullptr,actors);return;}
    auto all=actors;
    all.insert(all.end(),projectileOnly.begin(),projectileOnly.end());
    updateFrameGrids(nullptr,all);
    // The local infantry phase already owns hull contacts. Its bones remain
    // available to the host's projectile queries without delivering a second impulse.
    for(auto& target:soldierTargets)
        target->projectileOnly=std::find(projectileOnly.begin(),projectileOnly.end(),target->preview)!=projectileOnly.end();
}
void SoldierVehicleContacts::updateFrameGrids(SoldierPreview* primary,const std::vector<SoldierPreview*>& active){
    ++stamp;frameStarted=true;current=primary;
    for(auto i=soldierTargets.begin();i!=soldierTargets.end();) {
        auto found=std::find_if(active.begin(),active.end(),[&](auto* p){return &p->state().object==(*i)->object;});
        if(found==active.end()) {
            if((*i)->handle)soldiers.destroy((*i)->handle);
            i=soldierTargets.erase(i);
        }else {(*i)->preview=*found;++i;}
    }
    for(auto* p:active) {
        auto& object=p->collisionFrame().object;
        auto found=std::find_if(soldierTargets.begin(),soldierTargets.end(),[&](const auto& t){return t->object==&object;});
        if(found==soldierTargets.end()) {
            auto t=std::make_unique<SoldierTarget>();t->preview=p;t->object=&object;t->owner=&object;t->radius=[]{return 1.f;};
            soldierTargets.push_back(std::move(t));found=std::prev(soldierTargets.end());
        }
        auto& t=**found;t.projectileOnly=false;
        if(p->seated()||p->removed()) {if(t.handle){soldiers.destroy(t.handle);t.handle=nullptr;}}
        else if(!t.handle)t.handle=soldiers.create(t,object.worldPosition(),1);
        else {auto r=soldiers.update(t.handle,object.worldPosition(),1);if(!r.unchanged)t.handle=r.handle;}
    }
    for(auto& t:targets) {
        if(t->initialStatic) {
            auto& object=*t->owner;
            if(object.flags&1){if(t->binaryHandle){initialStatic.destroy(t->binaryHandle);t->binaryHandle=nullptr;}continue;}
            if(!t->binaryHandle||object.flags&0x00600000) {
                object.updateCollisionFlags(0,0x00600000);
                const auto position=object.worldPosition();const auto radius=t->radius();
                if(t->binaryHandle)t->binaryHandle=initialStatic.update(t->binaryHandle,position,radius);
                else t->binaryHandle=initialStatic.create(*t,position,radius);
            }
            continue;
        }
        if(t->live&&t->live->removed()){if(t->handle){vehicles.destroy(t->handle);t->handle=nullptr;}continue;}
        // Original grid insertion can decline a position (notably y==0).
        // Pooled projectiles start there and become spatial objects at launch.
        if(!t->handle)t->handle=vehicles.create(*t,t->owner->worldPosition(),t->radius());
        else {auto r=vehicles.update(t->handle,t->owner->worldPosition(),t->radius());if(!r.unchanged)t->handle=r.handle;}
    }
    if(optimizeInitialStatic){initialStatic.optimize();optimizeInitialStatic=false;}
}
void SoldierVehicleContacts::removeSoldier(SoldierPreview& soldier) {
    for(auto i=soldierTargets.begin();i!=soldierTargets.end();) {
        if((*i)->preview!=&soldier){++i;continue;}
        if((*i)->handle)soldiers.destroy((*i)->handle);
        i=soldierTargets.erase(i);
    }
    if(current==&soldier)current=nullptr;
    sourceSoldiers.clear();sourceQueried=false;
}
void SoldierVehicleContacts::remove(VehicleCollisionGraph& graph){
    for(auto i=targets.begin();i!=targets.end();++i)if((*i)->graph==&graph){if((*i)->handle)vehicles.destroy((*i)->handle);if((*i)->binaryHandle)initialStatic.destroy((*i)->binaryHandle);targets.erase(i);sourceVehicles.clear();sourceQueried=false;return;}
}
bool SoldierVehicleContacts::intersectsLine(V3 start,V3 end,ObjectNode& excludedRoot) {
    std::vector<ObjectNode*> roots;CollisionTraversalContext context;
    for(auto& t:targets)if(!t->live||!t->live->removed())roots.push_back(&t->graph->nodes.front()->object);
    return restrictedExitLineBlocked(start,end,roots,&excludedRoot,context);
}
bool SoldierVehicleContacts::explosionBlocked(V3 start,V3 direction,ObjectNode& excludedRoot) {
    std::vector<ObjectNode*> roots;CollisionTraversalContext context;
    for(auto& t:targets)if(!t->live||!t->live->removed())roots.push_back(&t->graph->nodes.front()->object);
    return originalExplosionObjectBlocked(start,direction,roots,&excludedRoot,context);
}
std::vector<SoldierPreview*> SoldierVehicleContacts::soldierRootsInSphere(V3 position,float radius){
    GridResults roots;
    queryCollisionSphereGrid(nullptr,soldiers,{CollisionCandidateRequest::Kind::Sphere,position,{},radius,ObjectNode::rootFlag},roots);
    std::vector<SoldierPreview*> result;
    result.reserve(roots.size());
    for(auto* root:roots)result.push_back(static_cast<SoldierTarget*>(root)->preview);
    return result;
}
void SoldierVehicleContacts::explosionCandidates(const ExplosionParameters& explosion,const std::function<void(VehicleDynamics&)>& visit) {
    GridResults result;queryCollisionSphereGrid(initialStatic.root(),vehicles,explosionSphereRequest(explosion),result);
    for(auto* entry:result){
        auto* body=static_cast<Target*>(entry)->live;
        if(body&&!body->removed())visit(*body);
    }
}
bool SoldierVehicleContacts::anyRootCandidate(const CollisionCandidateRequest& request,const std::function<bool(VehicleDynamics&)>& accept) {
    GridResults result;queryCollisionSphereGrid(initialStatic.root(),vehicles,request,result);
    for(auto* entry:result){
        auto* body=static_cast<Target*>(entry)->live;
        if(body&&accept(*body))return true;
    }
    return false;
}
CollisionObjectState SoldierVehicleContacts::state(Target& t,size_t index) {
    auto& graph=*t.graph;auto& n=*graph.nodes[index];auto& root=*graph.nodes.front();
    CollisionObjectState s;s.identity=reinterpret_cast<uintptr_t>(&n.object);s.position=n.object.worldPosition();
    s.radius=n.object.boundingRadius(graph.context);s.flags=n.object.flags;s.checkedStamp=t.checked[index];
    s.staticResponse=!n.mobile;
    s.groups=graph.model.nodes[index].collisionGroups|(t.live?t.live->collisionGroups:0);
    const auto* body=t.live?&t.live->body:t.placedBody;
    s.root={reinterpret_cast<uintptr_t>(&root.object),root.object.boundingRadius(graph.context),false,true,root.mobile,
        body?body->sleeping():true,body?body->linear.velocity:V3{0,0,0}};
    return s;
}
void SoldierVehicleContacts::beginVehicle(VehicleDynamics&) {
    sourceQueried=false;sourceVehicles.clear();sourceSoldiers.clear();
}
void SoldierVehicleContacts::gatherVehicle(VehicleDynamics& physics,size_t index,float dt) {
    if(!frameStarted||physics.removed())return;
    if(!sourceQueried) {
        auto& node=physics.graph.nodes[index]->object;
        auto request=collisionCandidateRequest(node.worldPosition(),node.boundingRadius(physics.graph.context),physics.body.linear.velocity,dt,false);
        queryCollisionSphereGrid(nullptr,soldiers,*request,sourceSoldiers);sourceQueried=true;
        queryCollisionSphereGrid(initialStatic.root(),vehicles,*request,sourceVehicles);
    }
    for(auto& t:targets)if(t->live==&physics) {
        // checkObjectVsObjects stamps only an awake source, before enumerating
        // candidates (0x3f364..0x3f380). Sleeping nodes remain eligible targets.
        t->checked[index]=stamp;
        for(auto* entry:sourceVehicles){
            auto* target=static_cast<Target*>(entry);
            for(auto other:target->order)vehiclePair(*t,index,*target,other,dt);
        }
        for(auto* entry:sourceSoldiers){
            auto* target=static_cast<SoldierTarget*>(entry);
            if(!target->projectileOnly&&!target->preview->seated())pair(*t,index,*target->preview,true,dt);
        }
        return;
    }
}
void SoldierVehicleContacts::gatherSoldier(float dt) {if(current)gatherSoldier(*current,dt);}
void SoldierVehicleContacts::gatherSoldier(SoldierPreview& soldier,float dt) {
    if(soldier.seated()||soldier.removed())return;
    for(auto& target:soldierTargets)if(target->preview==&soldier)target->checked=stamp;
    auto s=soldier.collisionState();auto request=collisionCandidateRequest(s.position,s.radius,s.root.velocity,dt,false);
    auto soldierPair=[&](SoldierTarget& target,const CollisionRootState* mountedRoot){
        // The local player's later collision phase owns the human/bot pair.
        // A sleeping or mounted local body does not gather walking contacts.
        if(target.projectileOnly&&!mountedRoot&&!target.preview->state().sleeping())return;
        auto other=target.preview->collisionState();other.checkedStamp=target.checked;
        if(mountedRoot)other.root=*mountedRoot;
        ObjectPairCalls calls;
        calls.selectVertices=[&](PairSide side,uint8_t)->std::function<uint32_t()> {
            auto& points=(side==PairSide::Source?soldier:*target.preview).collisionPoints();
            return [&points]{return uint32_t(points.points().size());};
        };
        calls.check=[&](PairSide side,float,float){
            auto& first=soldier.collisionFrame();auto& second=target.preview->collisionFrame();
            if(side==PairSide::Source)separateSoldiers(first,second);else separateSoldiers(second,first);
        };
        dispatchObjectPair(soldier.collisionState(),other,dt,stamp,calls);
    };
    GridResults result;queryCollisionSphereGrid(initialStatic.root(),vehicles,*request,result);
    for(auto* entry:result){
        auto* t=static_cast<Target*>(entry);
        const auto attachedHere=[&](const auto& actor){return actor->object->parent && &actor->object->root()==entry->owner;};
        if(std::none_of(soldierTargets.begin(),soldierTargets.end(),attachedHere)){
            for(auto index:t->order)pair(*t,index,soldier,false,dt);
        }else{
            const auto root=state(*t,0).root;
            for(auto* object:t->graph->responseObjects()){
                if(auto index=t->graph->findIndex(*object)){pair(*t,*index,soldier,false,dt);continue;}
                auto found=std::find_if(soldierTargets.begin(),soldierTargets.end(),[&](const auto& actor){return actor->object==object;});
                if(found!=soldierTargets.end())soldierPair(**found,&root);
            }
        }
    }
    queryCollisionSphereGrid(nullptr,soldiers,*request,result);
    for(auto* entry:result)soldierPair(*static_cast<SoldierTarget*>(entry),nullptr);
}
std::optional<std::pair<VehicleDynamics*,size_t>> SoldierVehicleContacts::resolve(uint64_t identity) const {
    for(auto& t:targets)for(size_t i=0;i<t->graph->nodes.size();++i)
        if(reinterpret_cast<uintptr_t>(&t->graph->nodes[i]->object)==identity)return std::make_pair(t->live,i);
    return {};
}
void SoldierVehicleContacts::pointSegmentQuad(V3 start,V3 direction,GridSegmentResults& out,VerticalSegmentCells mode){
    vehicles.querySegment(start,direction,out,mode);soldiers.querySegment(start,direction,out,mode);
}
void SoldierVehicleContacts::pointSegmentBinary(V3 start,V3 direction,GridSegmentResults& out){queryBinSegment(initialStatic.root(),start,direction,out);}
bool SoldierVehicleContacts::considerPointCandidate(GridObject& candidate,const PointProjectileFrame& frame,ObjectNode& source,ObjectNode* controlled,uint32_t groups,PointProjectileContacts& contacts){
    const auto soldierTarget=[&](SoldierPreview& soldier,ObjectNode& target,V3 rootPosition,V3 linear,V3 angular){
        if(soldier.removed()||(target.flags&1)||&target==&source)return;
        if(groups&soldier.collisionState().groups)return;
        if(source.templateClass==0x9495&&controlled&&&target.root()==&controlled->root())return;
        auto* cache=target.collisionCache;if(!cache)return;
        // Mounted getLatencyPosition0xd4f10 bypasses history independently of
        // player type. Geometry keeps the soldier transform; speed is ROOT.
        CollisionTraversalContext context;
        contacts.considerObject(frame,reinterpret_cast<uintptr_t>(&target),target.worldPosition(),linear,
            [&](uint8_t lod,V3 p,V3 d,uint32_t material)->std::optional<CollisionMeshHit>{
                auto* faces=cache->getFaces(lod,context);return faces?faces->query(target.worldTransform(),p,d,material):std::optional<CollisionMeshHit>{};},
            [&](V3 p){return rootTangentSpeed(p,rootPosition,linear,angular);});
    };
    for(auto& t:soldierTargets)if(&candidate==t.get()){
        auto& soldier=*t->preview;
        if(!soldier.seated())soldierTarget(soldier,*candidate.owner,candidate.owner->worldPosition(),soldier.state().physics.velocity,soldier.state().angularVelocity);
        return true;
    }
    for(auto& t:targets)if(t.get()==&candidate){auto& graph=*t->graph;auto& root=graph.nodes.front()->object;
        if(&root==&source||(t->live&&t->live->removed()))return true;
        const V3 linear=t->live?t->live->body.linear.velocity:V3{0,0,0};
        const V3 angular=t->live?t->live->body.angular.velocity:V3{0,0,0};
        // Query the rebuilt original response chain. A mounted soldier remains
        // at its appended seat-child position, never a second root-grid entry.
        for(auto* object:graph.responseObjects()){
            // Disabled dynamic children can await ObjectManager's deferred
            // destruction after their actor registry entry has been retired.
            // Apply the existing object flag gate before authored-node lookup.
            if(object->flags&1)continue;
            auto soldier=std::find_if(soldierTargets.begin(),soldierTargets.end(),[&](const auto& s){return s->object==object;});
            if(soldier!=soldierTargets.end()){soldierTarget(*(*soldier)->preview,*object,root.worldPosition(),linear,angular);continue;}
            const auto index=graph.index(*object);auto& n=*graph.nodes[index];
            if((n.object.flags&1)||(groups&(graph.model.nodes[index].collisionGroups|(t->live?t->live->collisionGroups:0))))continue;
            contacts.considerObject(frame,reinterpret_cast<uintptr_t>(&n.object),n.object.worldPosition(),linear,
                [&](uint8_t lod,V3 p,V3 d,uint32_t material)->std::optional<CollisionMeshHit>{auto* faces=n.cache.getFaces(lod,graph.context);return faces?faces->query(n.object.worldTransform(),p,d,material):std::optional<CollisionMeshHit>{};},
                [&](V3 point){return rootTangentSpeed(point,root.worldPosition(),linear,angular);});
        }return true;
    }
    return false;
}
void SoldierVehicleContacts::pair(Target& t,size_t index,SoldierPreview& soldier,bool vehicleSource,float dt) {
    auto a=soldier.collisionState(),b=state(t,index);auto& graph=*t.graph;
    // The live world keeps advancing while the soldier is seated. Its local
    // preview clock must not alias the world's collision-checked counter.
    // World gathering precedes the explicit player response's stamp-1 reset.
    a.checkedStamp=stamp-1;
    if(&soldier!=current)for(const auto& target:soldierTargets)if(target->preview==&soldier)a.checkedStamp=target->checked;
    auto& node=graph.nodes[index]->object;auto& root=graph.nodes.front()->object;
    // 0x3b9b8..0x3b9c8: ResponsePhysics returns before geometry for
    // soldier-source/projectile-target; the manager chooses that direction.
    if(graph.model.nodes[index].type=="projectile")return;
    ObjectPairCalls calls;
    calls.selectVertices=[&](PairSide side,uint8_t lod)->std::function<uint32_t()> {
        bool fromSoldier=(side==PairSide::Source)!=vehicleSource;
        if(fromSoldier)return []{return 17u;};
        auto* v=graph.nodes[index]->cache.getVertices(lod,graph.context);return v?v->vertexCount:std::function<uint32_t()>{};
    };
    calls.check=[&](PairSide side,float seconds,float fraction) {
        demand((side==PairSide::Source)!=vehicleSource,"Unresolved vehicle-source contact direction");
        auto* faces=graph.nodes[index]->cache.getFaces(objectFaceCollisionLod(1,true),graph.context);if(!faces)return;
        auto shares=b.staticResponse||!b.root.mobile?ObjectResponseShares{fraction,0}:objectMassResponseShares(soldier.collisionMass(),t.mass,fraction);
        demand(shares.second==0||t.live,"Vehicle needs a two-body soldier impulse provider");
        auto& frame=soldier.collisionFrame();auto w=frame.object.worldTransform();
        SoldierObjectSweep sweep{a.position,a.position,a.root.velocity,b.root.velocity,
            {w.columns[0].xyz,w.columns[1].xyz,w.columns[2].xyz},seconds,shares,true,!b.staticResponse};
        SoldierObjectCalls c;
        c.query=[&](V3 p,V3 d,uint32_t material)->std::optional<ObjectGeometryHit>{
            auto h=faces->query(node.worldTransform(),p,d,material);if(!h)return {};
            return ObjectGeometryHit{h->point,h->normal,h->normalDistance,h->segmentDistance,h->material};
        };
        c.firstTangentSpeed=[&](V3 p){return rootTangentSpeed(p,frame.object.worldPosition(),frame.physics.velocity,V3{0,0,0});};
        c.secondTangentSpeed=[&](V3 p){const auto* body=t.live?&t.live->body:t.placedBody;
            return rootTangentSpeed(p,root.worldPosition(),b.root.velocity,body?body->angular.velocity:V3{0,0,0});};
        c.firstPosition=[&]{return frame.object.worldPosition();};c.secondPosition=[&]{return node.worldPosition();};
        c.firstCollision=[&](const ObjectContact& contact){
            // This soldier callback returns true on every branch. Every
            // dispatched notification therefore needs the hull callback next.
            demand(!t.placedBody,"Soldier contact with a placed vehicle needs its actual vehicle response callback");
            // 0xdea38 returns true before normal/support bookkeeping for the
            // exact object exited from; children are NOT excluded by root ID.
            if(!soldier.exitedVehicle(node)){
                soldier.collisionDamage(contact,reinterpret_cast<uintptr_t>(&node),graph.nodes[index]->mobile?std::optional<V3>{b.root.velocity}:std::nullopt,
                    {t.live,nullptr,graph.nodes[index]->mobile?b.root.velocity:V3{0,0,0}});
                soldier.vehicleLadderContact(t.ladders[index],contact.secondMaterial);
                if(contact.secondMaterial!=99){frame.support.collision(frame.response,contact.normal,false,contact.secondMaterial);soldier.landAfterCollision(contact.normal);}
            }
            return true;
        };
        c.secondCollision=[&](const ObjectContact& c){
            auto* a=soldier.obstacleArmor();return !t.live||t.live->collision(index,c,reinterpret_cast<uintptr_t>(&frame.object),a?&a->parameters:nullptr,{nullptr,&soldier,frame.physics.velocity},true);
        };
        c.firstImpulse=[&](const ObjectContact& contact){frame.response.accumulate(contact.relativePoint,contact.velocity,contact.normal,
            materials.lookup(contact.firstMaterial).values,materials.lookup(contact.secondMaterial).values,contact.penetration);};
        // ResponsePhysics's point loop0x3c498..0x3cac8 supplies the second own-node
        // impulse when its recovered mass share is nonzero. Use the same
        // actual response/root owners as the vehicle/vehicle callback below.
        c.secondImpulse=[&](const ObjectContact& contact){
            demand(t.live,"Missing mobile vehicle impulse provider");
            t.live->responses.at(index).accumulate(contact.relativePoint,contact.velocity,contact.normal,
                materials.lookup(contact.firstMaterial).values,materials.lookup(contact.secondMaterial).values,contact.penetration,&t.live->responses.at(0));
        };
        soldier.noteVehicleContacts(visitSoldierObjectContacts(soldier.collisionPoints(),sweep,c));
    };
    dispatchObjectPair(vehicleSource?b:a,vehicleSource?a:b,dt,stamp,calls);
}
void SoldierVehicleContacts::vehiclePair(Target& source,size_t sourceIndex,Target& target,size_t targetIndex,float dt) {
    // Frozen mobile models are not silently turned into immovable scenery.
    // Their body/response update providers must be connected before this pair.
    if((!source.live&&source.graph->nodes.front()->mobile)||(!target.live&&target.graph->nodes.front()->mobile))return;
    auto a=state(source,sourceIndex),b=state(target,targetIndex);
    ObjectPairCalls calls;
    calls.selectVertices=[&](PairSide side,uint8_t lod)->std::function<uint32_t()> {
        auto& t=side==PairSide::Source?source:target;size_t i=side==PairSide::Source?sourceIndex:targetIndex;
        auto* v=t.graph->nodes[i]->cache.getVertices(lod,t.graph->context);return v?v->vertexCount:std::function<uint32_t()>{};
    };
    calls.check=[&](PairSide side,float seconds,float fraction) {
        ++vehicleChecks;
        auto& first=side==PairSide::Source?source:target;auto& second=side==PairSide::Source?target:source;
        size_t firstIndex=side==PairSide::Source?sourceIndex:targetIndex,secondIndex=side==PairSide::Source?targetIndex:sourceIndex;
        auto& firstNode=*first.graph->nodes[firstIndex];auto& secondNode=*second.graph->nodes[secondIndex];
        auto& firstRoot=first.graph->nodes.front()->object;auto& secondRoot=second.graph->nodes.front()->object;
        auto* points=first.graph->vertices(firstIndex,0);if(!points)return;
        auto* faces=secondNode.cache.getFaces(objectFaceCollisionLod(firstRoot.boundingRadius(first.graph->context),false),second.graph->context);if(!faces)return;
        const bool firstOwn=firstNode.mobile,secondOwn=secondNode.mobile;
        // Root mobile nodes determine mass sharing, not a turret's own node.
        // 0x3c0ac..0x3c270: missing first root => (0,+1); present first
        // but missing second own/root node => (1,0). Preserve the +1 sign.
        const bool firstMobile=first.graph->nodes.front()->mobile,secondMobile=second.graph->nodes.front()->mobile;
        auto shares=!firstMobile?ObjectResponseShares{0,fraction}:
            secondOwn&&secondMobile?objectMassResponseShares(first.mass,second.mass,fraction):ObjectResponseShares{fraction,0};
        auto firstVelocity=first.live?first.live->body.linear.velocity:V3{0,0,0};
        auto secondVelocity=second.live?second.live->body.linear.velocity:V3{0,0,0};
        auto w=firstNode.object.worldTransform();
        SoldierObjectSweep sweep{firstNode.object.worldPosition(),firstRoot.worldPosition(),firstVelocity,secondVelocity,
            {w.columns[0].xyz,w.columns[1].xyz,w.columns[2].xyz},seconds,shares,firstOwn,secondOwn};
        SoldierObjectCalls c;
        c.query=[&](V3 p,V3 d,uint32_t material)->std::optional<ObjectGeometryHit>{
            auto h=faces->query(secondNode.object.worldTransform(),p,d,material);if(!h)return {};
            return ObjectGeometryHit{h->point,h->normal,h->normalDistance,h->segmentDistance,h->material};
        };
        c.firstTangentSpeed=[&](V3 p){return rootTangentSpeed(p,firstRoot.worldPosition(),firstVelocity,first.live?first.live->body.angular.velocity:V3{0,0,0});};
        c.secondTangentSpeed=[&](V3 p){return rootTangentSpeed(p,secondRoot.worldPosition(),secondVelocity,second.live?second.live->body.angular.velocity:V3{0,0,0});};
        c.firstPosition=[&]{return firstNode.object.worldPosition();};c.secondPosition=[&]{return secondNode.object.worldPosition();};
        // SimpleObject's collision path excludes a projectile peer from
        // ordinary Armor collision damage; its own notification still runs.
        c.firstCollision=[&](const ObjectContact& c){if(second.graph->model.nodes[secondIndex].type=="projectile")return true;auto* a=second.live?second.live->armorFor(secondIndex):nullptr;
            return !first.live||first.live->collision(firstIndex,c,reinterpret_cast<uintptr_t>(&secondNode.object),a?&a->parameters:nullptr,{second.live,nullptr,secondOwn?secondVelocity:V3{0,0,0}});};
        c.secondCollision=[&](const ObjectContact& c){if(first.graph->model.nodes[firstIndex].type=="projectile")return true;auto* a=first.live?first.live->armorFor(firstIndex):nullptr;
            return !second.live||second.live->collision(secondIndex,c,reinterpret_cast<uintptr_t>(&firstNode.object),a?&a->parameters:nullptr,{first.live,nullptr,firstOwn?firstVelocity:V3{0,0,0}},true);};
        auto impulse=[&](Target& t,size_t i,const ObjectContact& contact){
            demand(t.live,"Missing mobile vehicle impulse provider");
            t.live->responses.at(i).accumulate(contact.relativePoint,contact.velocity,contact.normal,
                materials.lookup(contact.firstMaterial).values,materials.lookup(contact.secondMaterial).values,contact.penetration,&t.live->responses.at(0));
        };
        c.firstImpulse=[&](const ObjectContact& contact){impulse(first,firstIndex,contact);};
        c.secondImpulse=[&](const ObjectContact& contact){impulse(second,secondIndex,contact);};
        vehicleContacts+=visitVehicleObjectContacts(points->vertices,sweep,c,first.graph->model.nodes[firstIndex].type=="projectile");
    };
    dispatchObjectPair(a,b,dt,stamp,calls);
}
}
