// SPDX-License-Identifier: GPL-3.0-or-later
#include "vehicle_graph.hpp"
#include "collision_transform.hpp"
#include "vehicle_sonar.hpp"
#include <algorithm>
#include <limits>
#include <sstream>
namespace bf {
void VehicleCollisionGraph::setStationSonar(size_t owner,bool occupied){
    if(auto* sonar=vehicleSeatSonar(nodes.at(owner)->object,context)){
        if(sonar->flagCalls.addUpdate)sonar->updateFlags(occupied?0x1000:0,occupied?0:0x1000);
        // A standalone graph has no ObjectManager. Its active bit is imported when registered.
        else if(occupied)sonar->flags|=0x1000;
        else sonar->flags&=~0x1000;
    }
}
void VehicleCollisionGraph::setStationOccupied(size_t owner,bool occupied,bool exitPlayer){
    if(occupied)nodes.front()->object.firstVehicleEntry();
    if(!exitPlayer)setStationSonar(owner,occupied);
    const auto& pco=model.nodes.at(owner);
    bool disable=false;
    for(const char* key:{"disablespawnpointsonenter","setdisablespawnpointsonenter"})
        if(pco.properties.count(key))disable=pco.scalar(key)!=0;
    if(!disable)return;
    // init0x1539f0 retains the full descendant SpawnPoint list. enter0x1550a4
    // and exit0x157930 write its active bytes, rather than a visibility flag.
    for(size_t i=0;i<nodes.size();++i)
        if(model.nodes[i].type=="spawnpoint"&&modelIndex.contains(owner,i))nodes[i]->spawnPointActive=!occupied;
}
VehicleCollisionGraph::VehicleCollisionGraph(const VehicleModel& m,const std::map<std::string,Mesh>& meshes):model(m),modelIndex(m) {
    demand(!m.nodes.empty()&&m.nodes.front().parent==-1,"Vehicle graph lacks a root");
    nodes.reserve(m.nodes.size());objectIndices.reserve(m.nodes.size());
    vertexIndices.reserve(m.nodes.size());geometryIndices.reserve(m.nodes.size());
    for(size_t i=0;i<m.nodes.size();++i){nodes.push_back(std::make_unique<Node>());objectIndices.emplace(&nodes.back()->object,i);}
    std::vector<ObjectNode*> lastChild(nodes.size(),nullptr);
    for(size_t i=0;i<nodes.size();++i) {
        auto& n=*nodes[i];const auto& source=m.nodes[i];auto& object=n.object;
        auto enabled=[&](const char* key){return source.properties.count(key)&&source.scalar(key)==1;};
        n.mobile=enabled("hasmobilephysics")||source.type=="wing"||source.type=="floatingbundle"||source.type=="engine"||source.type=="spring";
        if(n.mobile)physicsRegistrations.push_back(i);
        // SimpleObject construction calls setResponsePhysicsComponent
        // unconditionally. Own mobile physics selects Response/StaticResponse;
        // hasResponsePhysics is a separate template flag, not interface existence.
        // Retain the interface for collidable nodes such as rotating ramps.
        n.hasResponse=enabled("hasresponsephysics")||enabled("hascollisionphysics");
        // Specialized PhysicsNodes can be mobile even when their template
        // selects StaticResponse. The response factory reads template bits 3/0.
        n.dynamicResponse=enabled("hasmobilephysics")&&!enabled("haspointphysics");
        object.flags=(source.initiallyVisible()?2u:0u)|(i==0?ObjectNode::rootFlag:0)|(enabled("hascollisionphysics")?0x200:0)|ObjectNode::boundsDirty;
        if(source.type=="kit")object.flags|=0x400; // Kit constructor pickup-query flag.
        object.cachedBoundingRadius=.01f; // BObject constructor, invalidated by placement/child creation.
        object.world=originalMatrixMultiply(source.model,m.world);object.relative=source.relative;
        object.refreshGrid=[](ObjectNode&){}; // No world grid exists in this projection.
        if(source.parent>=0) {
            auto& parent=nodes.at(source.parent)->object;object.parent=&parent;parent.flags|=0x01000000;
            if(!parent.firstChild)parent.firstChild=&object;
            else lastChild[source.parent]->sibling=&object;
            lastChild[source.parent]=&object;
            if(parent.lod)parent.lod->children.push_back(&object);
        }
        // Template CIDs are shared by construction, control, collision and AI.
        static const std::map<std::string,uint32_t> classes{
            {"bundle",0x9471},{"camera",0x9472},{"engine",0x9476},{"entrypoint",0x9477},
            {"floatingbundle",0x9478},{"rotationalbundle",0x947d},{"simpleobject",0x947e},
            {"wing",0x9483},{"animatedbundle",0x949c},{"lodobject",lodObjectTemplateClass},
            {"playercontrolobject",playerControlTemplateClass},{"seatobject",0xc4c6},
            {"kit",0x9496},{"spring",0x9481},{"firearms",0x9494},{"firearmsbundle",0x9499},
            {"landinggear",0x94ae},{"sonarobject",0xc4c9},{"supplydepot",0x94a4},
            // BFSpawnPointTemplate::getClassID8876ac reads CID949d at8f02d4.
            // Child spawn points still participate in canonical control walks.
            {"spawnpoint",0x949d},{"objectspawner",0x94a1} // ObjectSpawnerTemplate0x82595c, CID at0x8f02dc.
        };
        if(auto id=classes.find(source.type);id!=classes.end())object.templateClass=id->second;
        if(source.type=="lodobject") {
            object.lod=&n.lod;
            n.lod.selectorClass=source.lodSelectorClass;
            n.lod.relativeLevel=[](const ObjectNode&){return 0u;}; // Explicit highest-detail fixture.
        }
        bindGeometry(i,meshes);
        n.cache.owner=&object;object.collisionCache=&n.cache;n.link.owner=&object;
        if(n.hasResponse) {
            object.response=&n.link;
            n.link.shouldCheck=[p=&n](CollisionTraversalContext& c){
                return shouldCheckObjectCollision(p->object.flags,p->object.geometry!=nullptr,p->cache.eligibilityCalls(c));
            };
        }
    }
}
VehicleCollisionGraph::~VehicleCollisionGraph() {
    // Lifetime safety for the native stable-object adapter: a soldier may
    // outlive the viewer world. Unlink external children before model storage.
    for(auto& node:nodes)for(auto* child=node->object.firstChild;child;){
        auto* next=child->sibling;if(!findIndex(*child))node->object.removeChild(*child);child=next;
    }
}
void VehicleCollisionGraph::bindGeometry(size_t index,const std::map<std::string,Mesh>& meshes) {
    auto& n=*nodes.at(index);const auto& source=model.nodes.at(index);
    if(source.mesh.empty())return;
    n.mesh=index==0&&equipmentSupport?equipmentSupport.get():&meshes.at(source.mesh);
    n.binding=std::make_unique<MeshCollisionBinding>(n.mesh->collisionLods,selections[source.mesh]);
    n.binding->standardScale=source.meshScale;
    // BStandardMesh copies template scale before its first same-scale setter.
    // Non-unit template scale alone consequently leaves the serialized box intact.
    const auto box=n.mesh->bounds.rescaled(source.meshScale,source.meshScale);
    n.binding->geometry.localBounds=[box]{return box;};
    n.binding->geometry.radius=[radius=box.originRadius()]{return radius;};
    n.binding->geometry.queryScale=[scale=source.meshScale]()->std::optional<V3>{return scale;};
    n.object.geometry=&n.binding->geometry;
    vertexIndices.emplace(&n.binding->vertices,index);geometryIndices.emplace(&n.binding->geometry,index);
}
void VehicleCollisionGraph::alignEquipmentSupport(const std::string& displayPart,const std::map<std::string,Mesh>& meshes) {
    const auto& base=model.nodes.front();
    const auto* physical=nodes.front()->mesh;
    if(!physical||physical->collisionLods.empty()||physical->collisionLods.front().vertices.empty()||!(base.meshScale.y>0))return;
    auto part=std::find_if(model.nodes.begin(),model.nodes.end(),[&](const auto& n){return n.name==displayPart;});
    const auto& support=part==model.nodes.end()?base:*part;
    if(support.mesh.empty())return;
    float lowest=std::numeric_limits<float>::infinity();
    const auto local=originalMatrixMultiply(support.model,originalRigidInverse(base.model));
    for(const auto& material:meshes.at(support.mesh).parts)for(auto index:material.indices){
        const auto p=material.vertices[index].position*support.meshScale;
        lowest=std::min(lowest,simd_mul(local,simd_make_float4(p,1)).y);
    }
    if(!std::isfinite(lowest))return;
    const auto& points=physical->collisionLods.front().vertices;
    const auto bottom=std::min_element(points.begin(),points.end(),[](const auto& a,const auto& b){return a.position.y<b.position.y;});
    const float shift=lowest/base.meshScale.y-bottom->position.y;
    if(std::abs(shift)<0.0001f)return;
    // Translate the collision plate in the equipment's local frame. Terrain,
    // buildings and moving decks then use their ordinary contact response.
    auto mesh=std::make_unique<Mesh>(*physical);
    for(auto& lod:mesh->collisionLods){
        lod.minimum=lod.maximum=V3{};
        for(auto& vertex:lod.vertices){
            vertex.position.y+=shift;
            lod.minimum=simd_min(lod.minimum,vertex.position);lod.maximum=simd_max(lod.maximum,vertex.position);
        }
        for(auto& node:lod.bspNodes)if(node.faces.empty())node.planePoint.y+=shift;
        mesh->bounds.minimum=simd_min(mesh->bounds.minimum,lod.minimum);
        mesh->bounds.maximum=simd_max(mesh->bounds.maximum,lod.maximum);
    }
    for(auto& triangle:mesh->collision){triangle.a.y+=shift;triangle.b.y+=shift;triangle.c.y+=shift;}
    equipmentSupport=std::move(mesh);
    refreshGeometry(0,meshes);
}
void VehicleCollisionGraph::refreshGeometry(size_t index,const std::map<std::string,Mesh>& meshes) {
    auto& n=*nodes.at(index);
    if(n.binding){vertexIndices.erase(&n.binding->vertices);geometryIndices.erase(&n.binding->geometry);}
    n.object.geometry=nullptr;n.binding.reset();n.mesh=nullptr;
    bindGeometry(index,meshes);
    for(auto& node:nodes){node->cache.markDirty();node->link.dirty=true;}
    n.object.updateFlags(n.mesh?0x00800000u:0,n.mesh?0:0x00800000u);
    n.object.updateCollisionFlags(0x00280020);
}
std::optional<size_t> VehicleCollisionGraph::findIndex(const ObjectNode& object) const {
    if(auto found=objectIndices.find(&object);found!=objectIndices.end())return found->second;
    return {};
}
std::vector<ObjectNode*> VehicleCollisionGraph::responseObjects() {
    demand(nodes.front()->hasResponse,"Vehicle root lacks an ordinary response");
    std::vector<ObjectNode*> result;
    for(auto* link=&nodes.front()->link;link;link=link->getNext(context))result.push_back(link->owner);
    return result;
}
size_t VehicleCollisionGraph::index(const ObjectNode& object) const {
    if(auto found=objectIndices.find(&object);found!=objectIndices.end())return found->second;
    std::ostringstream reason;
    reason<<"Unknown vehicle graph node in "<<model.name<<": external template 0x"<<std::hex<<object.templateClass
          <<", flags 0x"<<object.flags<<std::dec<<", response "<<bool(object.response)<<", parent ";
    if(object.parent){
        if(auto index=findIndex(*object.parent))reason<<*index<<" ("<<model.nodes[*index].name<<")";
        else reason<<"external template 0x"<<std::hex<<object.parent->templateClass;
    }else reason<<"none";
    throw std::runtime_error(reason.str());
}
std::vector<size_t> VehicleCollisionGraph::responseOrder() {
    demand(nodes.front()->hasResponse,"Vehicle root lacks an ordinary response");
    std::vector<size_t> result;
    for(auto* object:responseObjects())if(auto bound=findIndex(*object))result.push_back(*bound);
    // This projection is for authored vehicle node solvers. Dynamic children
    // retain their actual position in responseObjects(), used by point queries.
    return result;
}
void VehicleCollisionGraph::visitWorldResponses(std::optional<size_t> controlledOwner,const std::function<void(size_t)>& visit) {
    // ResponsePhysicsManager::update checks the registered root before walking
    // its live +0x40 chain, then checks the individual owner before each call.
    // Only dynamic, ordinary roots enter this list (addObject at 0x3e864).
    auto& root=*nodes.front();
    if(!root.dynamicResponse||!root.hasResponse||(root.object.flags&0x201)!=0x200)return;
    for(auto* link=&root.link;link;link=link->getNext(context)){
        auto index=findIndex(*link->owner);
        if(!index)continue; // Attached soldiers and carried vehicles have their own simulation owner.
        const auto& node=*nodes[*index];
        if(!node.dynamicResponse||node.separatePhysicsUpdate||(node.object.flags&0x201)!=0x200)continue;
        if(controlledOwner&&modelIndex.controlOwner(*index)==controlledOwner)continue;
        visit(*index);
    }
}
std::vector<size_t> VehicleCollisionGraph::worldPhysicsOrder() const {
    std::vector<size_t> result;
    visitWorldPhysics(std::nullopt,[&](size_t i){result.push_back(i);});
    return result;
}
void VehicleCollisionGraph::visitWorldPhysics(std::optional<size_t> controlledOwner,const std::function<void(size_t)>& visit) const {
    // Manager registration is newest first (0x37694). The pass tests the
    // current owner's flags and separate-update byte before each call (0x377dc).
    for(auto it=physicsRegistrations.rbegin();it!=physicsRegistrations.rend();++it){
        const size_t i=*it;const auto& node=*nodes[i];
        if((node.object.flags&1)||node.separatePhysicsUpdate)continue;
        if(controlledOwner&&modelIndex.controlOwner(i)==controlledOwner)continue;
        visit(i);
    }
}
void VehicleCollisionGraph::assignControlledPhysics(size_t owner){assignControlledPhysics(owner,true);}
void VehicleCollisionGraph::assignControlledPhysics(size_t owner,bool assigned){
    std::function<void(Node&)> visit=[&](Node& node){
        if(node.mobile)node.separatePhysicsUpdate=assigned; // StaticPhysicsNode virtual is blr.
        node.assignedUpdateFrequency=assigned?10:0;
        for(auto* child=node.object.child(context);child;child=child->sibling){
            if(child->templateClass==playerControlTemplateClass||child->templateClass==0x9493)continue;
            visit(*nodes.at(index(*child)));
        }
    };
    visit(*nodes.at(owner));
}
std::vector<size_t> VehicleCollisionGraph::playerPhysicsOrder(size_t owner,bool nested) {
    std::vector<size_t> result;
    std::function<void(size_t)> visit=[&](size_t i){
        auto& n=*nodes.at(i);if(!n.mobile)return;
        for(auto* child=n.object.child(context);child;child=child->sibling) {
            if(child->flags&1)continue;
            if(!nested&&(child->templateClass==playerControlTemplateClass||child->templateClass==0x9493))continue;
            visit(index(*child));
        }
        // PhysicsNodeManager's explicit-node branch still checks disabled.
        if(!(n.object.flags&1))result.push_back(i);
    };visit(owner);return result;
}
std::vector<size_t> VehicleCollisionGraph::playerCollisionOrder(size_t owner,bool nested) {
    std::vector<size_t> result;
    std::function<void(size_t)> visit=[&](size_t i){
        auto& n=*nodes.at(i);
        if(n.hasResponse&&(n.object.flags&0x200)&&!(n.object.flags&1))result.push_back(i);
        for(auto* child=n.object.child(context);child;child=child->sibling) {
            if(child->flags&1)continue;
            if(!nested&&(child->templateClass==playerControlTemplateClass||child->templateClass==0x9493))continue;
            visit(index(*child));
        }
    };visit(owner);return result;
}
const Mesh* VehicleCollisionGraph::resolvedMesh(size_t index,uint32_t request) {
    auto* selected=nodes.at(index)->cache.getVertices(request,context);if(!selected)return nullptr;
    if(auto found=vertexIndices.find(selected);found!=vertexIndices.end())return nodes[found->second]->mesh;
    throw std::runtime_error("Vehicle collision resolved an unbound interface");
}
const Mesh* VehicleCollisionGraph::geometryMesh(size_t index) {
    auto* geometry=objectQueryGeometry(nodes.at(index)->object,context);if(!geometry)return nullptr;
    if(auto found=geometryIndices.find(geometry);found!=geometryIndices.end())return nodes[found->second]->mesh;
    throw std::runtime_error("Vehicle geometry resolved an unbound interface");
}
std::optional<GeometryBounds> VehicleCollisionGraph::physicsBounds(size_t index) {
    auto& owner=nodes.at(index)->object;
    // PhysicsNode queries IID_IGeometry before searching composite LODs. It
    // does not request collision vertices or change the collision LOD.
    auto* geometry=owner.geometry;
    if(!geometry&&owner.registeredGeometry)geometry=owner.registeredGeometry->geometry;
    if(!geometry)geometry=objectQueryGeometry(owner,context);
    if(!geometry)return {};
    demand(bool(geometry->localBounds),"Vehicle physics requires the selected geometry instance bounds");
    return geometry->localBounds();
}
const CollisionMeshData* VehicleCollisionGraph::vertices(size_t index,uint32_t request) {
    auto* selected=nodes.at(index)->cache.getVertices(request,context);if(!selected)return nullptr;
    if(auto found=vertexIndices.find(selected);found!=vertexIndices.end()) {auto i=found->second;
        return selectedCollisionMesh(nodes[i]->mesh->collisionLods,selections.at(model.nodes[i].mesh));
    }
    throw std::runtime_error("Vehicle collision resolved unbound vertices");
}
}
