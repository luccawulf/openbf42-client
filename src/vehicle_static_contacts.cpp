// SPDX-License-Identifier: GPL-3.0-or-later
#include "vehicle_static_contacts.hpp"
#include "object_world_registry.hpp"
#include "soldier_object.hpp"
#include "object_line_query.hpp"
namespace bf {
ObjectWorldGridParameters VehicleStaticContacts::projectedGrid(float size){
    return {V3{size*.5f,0,size*.5f},0,32,size*2,true};
}
VehicleStaticContacts::VehicleStaticContacts(const Scene& scene,float size):VehicleStaticContacts(scene,projectedGrid(size)){}
VehicleStaticContacts::VehicleStaticContacts(const Scene& scene,const ObjectWorldGridParameters& shape):
    quad(shape.center,shape.minimumRadius,shape.extent),otherQuad(shape.center,shape.minimumRadius,shape.extent),
    routing(schedule,binary,quad,otherBinary,otherQuad) {
    for(const auto& instance:scene.instances) {
        const auto& mesh=scene.meshes.at(instance.mesh);if(mesh.collisionLods.empty())continue;
        auto shape=std::make_unique<Shape>();auto& s=*shape;
        s.obstacle=instance.type=="obstacle";s.objectId=instance.objectId;s.collisionGroups=instance.collisionGroups;
        s.object.flags=collisionCandidateFlags|0x802;s.object.world=instance.matrix;
        V3 scale;
        for(unsigned i=0;i<3;++i){scale[i]=simd::length(s.object.world.columns[i].xyz);demand(std::isfinite(scale[i])&&scale[i]>0,"Invalid scenery scale");s.object.world.columns[i].xyz/=scale[i];}
        auto& w=s.object.world;
        demand(std::fabs(simd::dot(w.columns[0].xyz,w.columns[1].xyz))<.0001f&&
            std::fabs(simd::dot(w.columns[0].xyz,w.columns[2].xyz))<.0001f&&
            std::fabs(simd::dot(w.columns[1].xyz,w.columns[2].xyz))<.0001f,"Unresolved scenery shear");
        bool tree=instance.mesh.rfind("treemesh/",0)==0;
        s.scale=scale;s.tree=tree;
        if(instance.moving){s.sceneInstance=&instance;s.poseRevision=instance.poseRevision;movingShapes.push_back(&s);}
        s.binding=std::make_unique<MeshCollisionBinding>(mesh.collisionLods,selections[instance.mesh],tree?MeshCollisionBinding::Kind::Tree:MeshCollisionBinding::Kind::Standard);
        if(tree)s.binding->treeWorld=treeCollisionTransform(w,scale);else s.binding->standardScale=scale;
        s.radius=GeometryBounds{mesh.bounds.minimum*scale,mesh.bounds.maximum*scale}.originRadius();
        s.object.cachedBoundingRadius=s.radius;
        s.object.geometry=&s.binding->geometry;s.cache.owner=&s.object;
        s.binding->geometry.radius=[p=&s]{return p->radius;};
        s.binding->geometry.queryScale=[scale]()->std::optional<V3>{return scale;};
        s.grid={&s.object,[p=&s]{return p->radius;}};s.entry={&s.grid,0,0,nextGridId++};
        routing.bindFlagRouting(s.entry);routing.registerObject(s.entry);schedule.refresh(s.entry);shapes.push_back(std::move(shape));
    }
    schedule.drain(routing.calls());
}
void VehicleStaticContacts::synchronizeScene() {
    for(auto* shape:movingShapes) {
        auto& s=*shape;const auto& instance=*s.sceneInstance;
        if(s.poseRevision==instance.poseRevision)continue;
        auto world=instance.matrix;
        for(unsigned axis=0;axis<3;++axis) {
            demand(std::fabs(simd::length(world.columns[axis].xyz)-s.scale[axis])<.0001f,"Animated scenery changed collision scale");
            world.columns[axis].xyz/=s.scale[axis];
        }
        s.object.world=world;if(s.tree)s.binding->treeWorld=treeCollisionTransform(world,s.scale);
        // The original relative-transform setter dispatches +0x24 with
        // 0x00500020 (0x7fe49c..7fe4b4). This flattened adapter has absolute
        // root poses; the same grid invalidation is drained in its next phase.
        s.object.updatePoseFlags(0x00500020);s.poseRevision=instance.poseRevision;
    }
}
ObjectNode& VehicleStaticContacts::addMeshRoot(uint64_t identity,const std::string& meshName,
    const Mesh& mesh,V3 scale,uint32_t flags,uint32_t templateClass) {
    demand((flags&ObjectNode::rootFlag)&&simd::all(simd::isfinite(scale))&&simd::all(scale>V3{0,0,0}),"Invalid persistent mesh root");
    auto shape=std::make_unique<Shape>();auto& s=*shape;s.objectId=identity;
    s.object.flags=flags;s.object.templateClass=templateClass;s.object.cachedBoundingRadius=.01f;
    s.binding=std::make_unique<MeshCollisionBinding>(mesh.collisionLods,selections[meshName]);s.binding->standardScale=scale;
    s.radius=GeometryBounds{mesh.bounds.minimum*scale,mesh.bounds.maximum*scale}.originRadius();
    s.binding->geometry.radius=[p=&s]{return p->radius;};s.binding->geometry.queryScale=[scale]()->std::optional<V3>{return scale;};
    s.object.geometry=&s.binding->geometry;s.cache.owner=&s.object;
    s.grid={&s.object,[p=&s]{CollisionTraversalContext context;return p->object.boundingRadius(context);}};
    s.entry={&s.grid,0,0,nextGridId++};routing.bindFlagRouting(s.entry);routing.registerObject(s.entry);schedule.refresh(s.entry);
    shapes.push_back(std::move(shape));return s.object;
}
void VehicleStaticContacts::removeMeshRoot(ObjectNode& object) {
    auto found=std::find_if(shapes.begin(),shapes.end(),[&](const auto& s){return &s->object==&object;});
    demand(found!=shapes.end(),"Unknown persistent mesh root");auto& entry=(*found)->entry;
    schedule.queued.erase(std::remove(schedule.queued.begin(),schedule.queued.end(),&entry),schedule.queued.end());
    routing.unregisterObject(entry);shapes.erase(found);candidates.objects.clear();reuse.reset();
}
GridResults VehicleStaticContacts::nearbyMeshes(V3 center,float radius) {
    GridResults results;
    queryBinSphere(binary.root(),center,radius,results);
    quad.query(center,radius,results);
    return results;
}
bool VehicleStaticContacts::intersectsLine(V3 start,V3 end) {
    synchronizeScene();
    CollisionTraversalContext context;std::vector<ObjectNode*> roots;
    for(auto& s:shapes)roots.push_back(&s->object);
    return restrictedExitLineBlocked(start,end,roots,nullptr,context);
}
bool VehicleStaticContacts::explosionBlocked(V3 start,V3 direction) {
    synchronizeScene();
    CollisionTraversalContext context;std::vector<ObjectNode*> roots;
    for(auto& s:shapes)roots.push_back(&s->object);
    return originalExplosionObjectBlocked(start,direction,roots,nullptr,context);
}
void VehicleStaticContacts::beginFrame(){synchronizeScene();schedule.drain(routing.calls());++stamp;reuse.reset();}
void VehicleStaticContacts::pointSegmentQuad(V3 start,V3 direction,GridSegmentResults& out){quad.querySegment(start,direction,out);}
void VehicleStaticContacts::pointSegmentBinary(V3 start,V3 direction,GridSegmentResults& out){queryBinSegment(binary.root(),start,direction,out);}
bool VehicleStaticContacts::considerPointCandidate(GridObject& candidate,const PointProjectileFrame& frame,ObjectNode& source,uint32_t groups,PointProjectileContacts& contacts){
    for(auto& shape:shapes)if(&shape->grid==&candidate){auto& s=*shape;
        if(&s.object==&source||(s.object.flags&1)||(s.collisionGroups&groups))return true;
        CollisionTraversalContext context;
        contacts.considerObject(frame,reinterpret_cast<uintptr_t>(&s.object),s.object.worldPosition(),V3{0,0,0},
            [&](uint8_t lod,V3 p,V3 d,uint32_t material)->std::optional<CollisionMeshHit>{auto* faces=s.cache.getFaces(lod,context);return faces?faces->query(s.object.worldTransform(),p,d,material):std::optional<CollisionMeshHit>{};},
            [](V3){return V3{0,0,0};});return true;
    }
    return false;
}
void VehicleStaticContacts::gather(VehicleCollisionGraph& graph,size_t index,const VehicleRootPhysics& body,
    VehicleResponse& response,VehicleResponse& rootResponse,const ContactMaterials& materials,float dt,
    const std::function<bool(const ObjectContact&,uint64_t)>& notify,uint32_t extraGroups) {
    auto& object=graph.nodes[index]->object;auto& root=graph.nodes.front()->object;
    const float rootRadius=root.boundingRadius(graph.context),radius=object.boundingRadius(graph.context);
    reuse.prepare(&object,false,[&](auto& result){
        auto request=collisionCandidateRequest(object.worldPosition(),radius,body.linear.velocity,dt,false);
        queryCollisionSphereGrid(binary.root(),quad,*request,result);
    });
    CollisionObjectState source;source.identity=reinterpret_cast<uintptr_t>(&object);source.position=object.worldPosition();
    source.radius=radius;source.flags=object.flags;source.groups=graph.model.nodes[index].collisionGroups|extraGroups;
    source.root={reinterpret_cast<uintptr_t>(&root),rootRadius,false,true,graph.nodes.front()->mobile,graph.nodes.front()->mobile&&body.sleeping(),body.linear.velocity};
    for(auto* candidate:candidates.objects) {
        Shape* target=nullptr;for(auto& shape:shapes)if(&shape->grid==candidate){target=shape.get();break;}
        demand(target,"Unknown scenery collision candidate");auto& s=*target;
        CollisionObjectState state;state.identity=reinterpret_cast<uintptr_t>(&s.object);state.position=s.object.worldPosition();state.radius=s.radius;
        state.root={state.identity,s.radius,false,true,false,false,V3{0,0,0}};state.flags=s.object.flags;state.staticResponse=true;state.groups=s.collisionGroups;
        ObjectPairCalls pair;
        pair.selectVertices=[&](PairSide side,uint8_t lod)->std::function<uint32_t()> {
            auto* v=side==PairSide::Source?graph.nodes[index]->cache.getVertices(lod,graph.context):s.cache.getVertices(lod,graph.context);
            return v?v->vertexCount:std::function<uint32_t()>{};
        };
        pair.check=[&](PairSide side,float seconds,float fraction){
            demand(side==PairSide::Source&&fraction==1,"Unresolved fixed-scenery pair branch");
            auto* points=graph.vertices(index);if(!points)return;
            auto* faces=s.cache.getFaces(objectFaceCollisionLod(source.root.radius,false),graph.context);if(!faces)return;
            auto w=object.worldTransform();simd::float3x3 basis{w.columns[0].xyz,w.columns[1].xyz,w.columns[2].xyz};
            SoldierObjectSweep sweep{object.worldPosition(),root.worldPosition(),body.linear.velocity,V3{0,0,0},basis,seconds,{1,0},true,true};
            SoldierObjectCalls calls;
            calls.query=[&](V3 p,V3 d,uint32_t filter)->std::optional<ObjectGeometryHit>{
                auto hit=faces->query(s.object.worldTransform(),p,d,filter);if(!hit)return {};
                return ObjectGeometryHit{hit->point,hit->normal,hit->normalDistance,hit->segmentDistance,hit->material};
            };
            calls.firstTangentSpeed=[&](V3 p){return rootTangentSpeed(p,root.worldPosition(),body.linear.velocity,body.angular.velocity);};
            calls.secondTangentSpeed=[](V3){return V3{0,0,0};};
            calls.firstPosition=[&]{return object.worldPosition();};calls.secondPosition=[&]{return s.object.worldPosition();};
            calls.firstCollision=[&](const auto& contact){
                ++notifications;
                // PCO::handleCollision 0x158580..0x1585d8: dispatch message 0
                // to an Obstacle and veto the impulse. This does not remove it.
                if(s.obstacle&&graph.model.nodes[index].type=="playercontrolobject"){++obstacleMessages;if(obstacleSound)obstacleSound(s.objectId,s.object.worldTransform());return false;}
                return !notify||notify(contact,reinterpret_cast<uintptr_t>(&s.object));
            };
            calls.secondCollision=[&](const auto&){
                ++notifications;
                // Obstacle::handleCollision 0x1535f8..0x153618, for a
                // non-soldier source (including vehicle suspension children).
                if(s.obstacle){++obstacleMessages;if(obstacleSound)obstacleSound(s.objectId,s.object.worldTransform());return false;}
                return true;
            };
            calls.firstImpulse=[&](const auto& c){response.accumulate(c.relativePoint,c.velocity,c.normal,
                materials.lookup(c.firstMaterial).values,materials.lookup(c.secondMaterial).values,c.penetration,&rootResponse);};
            contacts+=visitVehicleObjectContacts(points->vertices,sweep,calls,graph.model.nodes[index].type=="projectile");
        };
        dispatchObjectPair(source,state,dt,stamp,pair);
    }
}
}
