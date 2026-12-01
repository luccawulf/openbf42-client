// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_server_vehicle_sight.hpp"
#include "ai_server_spawn_selection.hpp"
#include "ai_sense_candidates.hpp"
#include "ai_sight_query.hpp"
#include "object_world_registry.hpp"
#include <algorithm>
#include <list>
#include <set>
namespace bf {
struct AiServerVehicleSight::Impl {
    struct Root {
        VehicleCollisionGraph* graph;
        const AiTemplateDefinition* definition;
        std::string declaration;
        GridObject grid;AiSenseObject ai;
        V3 position;float radius;
        QuadSphereGrid::Handle handle=nullptr;
        bool mover=false;
        bool bound=false;
        QuadSphereGrid::Handle sharedQuad=nullptr;
        BinSphereGrid::Handle sharedBin=nullptr;
    };
    const AiTemplateRegistry& templates;
    AiLiveInformationWorld& live;
    std::list<Root> roots;
    bool explicitGridUpdates=false;
    QuadSphereGrid quad;
    QuadSphereGrid* sharedQuad=nullptr;
    BinSphereGrid* sharedBin=nullptr;
    AiSightCollisionBindings* collision=nullptr;
    std::map<const ObjectNode*,Root*> nodeOwners;
    std::map<const GridObject*,Root*> gridOwners;
    std::vector<Root*> ordered;
    Impl(AiServerPlacedSpawnWorld& placed,AiLiveInformationWorld& world,const AiTemplateRegistry& templates,
        const ObjectWorldGridParameters& shape):templates(templates),live(world),quad(shape.center,shape.minimumRadius,shape.extent){
        placed.visitCollisionGraphs([&](VehicleCollisionGraph& graph,const VehicleRootPhysics&){
            add(graph);
        });
    }
    void add(VehicleCollisionGraph& graph){
        const auto& model=graph.model.nodes.front();const auto named=model.properties.find("aitemplate");
        auto& object=graph.nodes.front()->object;
        if(!(object.flags&0x200u))return; // getObjectsFromGrid at 1a3ec8 selects the collision cullers.
        auto& root=roots.emplace_back();root.graph=&graph;
        // The placed graph projects collision flags. The original mobile
        // physics-node factory additionally sets mover bit 8 on the object
        // at 19ba0c..20 for PointPhysicsNode and 19bb70..84 for PhysicsNode.
        root.mover=(object.flags&8u)||(model.type=="playercontrolobject"&&
            model.properties.count("hasmobilephysics")&&model.scalar("hasmobilephysics")==1.f);
        if(named!=model.properties.end())root.declaration=named->second;
        root.definition=templates.definition(root.declaration);
        root.grid={&object,[&graph,&object]{return object.boundingRadius(graph.context);}};
        root.position=object.worldPosition();root.radius=root.grid.radius();
        root.ai.side=[this,&object]{
            // Initial primary Real side is zero, including team-locked craft.
            // PCO::enter propagates changes via the attached AI, not its spawner's team.
            const auto* info=live.attached(object);return info?info->side:0;
        };
        root.ai.position=[&root]()->const V3&{return root.position;};
        root.ai.pluginFlags=[&root]{
            demand(root.definition,("Missing placed vehicle AI declaration: "+root.declaration).c_str());
            return root.definition->pluginMask;
        };
        root.handle=quad.create(root.grid,root.position,root.radius);
        gridOwners.emplace(&root.grid,&root);
        for(const auto& node:graph.nodes)nodeOwners.emplace(&node->object,&root);
    }
    ~Impl(){
        for(auto i=ordered.rbegin();i!=ordered.rend();++i){
            auto& root=**i;
            if(root.sharedBin)sharedBin->destroy(root.sharedBin);
            if(root.sharedQuad)sharedQuad->destroy(root.sharedQuad);
            for(const auto& node:root.graph->nodes)if(node->binding)collision->erase(node->binding->vertices);
        }
    }
    void remove(VehicleCollisionGraph& graph){
        auto found=nodeOwners.find(&graph.nodes.front()->object);
        if(found==nodeOwners.end())return;
        auto* root=found->second;
        if(root->sharedBin)sharedBin->destroy(root->sharedBin);
        if(root->sharedQuad)sharedQuad->destroy(root->sharedQuad);
        // A root can still be published after leaving the culler extent or
        // moving to zero Y. Neither case has a private membership to retire.
        if(root->handle)quad.destroy(root->handle);
        for(const auto& node:graph.nodes){
            if(root->bound&&node->binding)collision->erase(node->binding->vertices);
            nodeOwners.erase(&node->object);
        }
        gridOwners.erase(&root->grid);
        ordered.erase(std::remove(ordered.begin(),ordered.end(),root),ordered.end());
        roots.erase(std::find_if(roots.begin(),roots.end(),[root](const auto& r){return &r==root;}));
    }
    void bindOrdered(QuadSphereGrid& q,BinSphereGrid& b,const std::vector<Registration>& registrations,AiSightCollisionBindings& meshes){
        demand(!sharedQuad||(sharedQuad==&q&&sharedBin==&b&&collision==&meshes),"Placed vehicle registration changed spatial owners");
        std::set<const ObjectNode*> supplied;
        for(const auto& registration:registrations){
            auto it=nodeOwners.find(registration.root);
            demand(it!=nodeOwners.end()&&it->second->grid.owner==registration.root,"Registration requires a placed collision root");
            demand(!it->second->bound&&supplied.insert(registration.root).second,"Duplicate placed vehicle registration");
        }
        sharedQuad=&q;sharedBin=&b;collision=&meshes;
        for(const auto& registration:registrations){
            auto& root=*nodeOwners.at(registration.root);auto& graph=*root.graph;
            root.position=root.grid.owner->worldPosition();root.radius=root.grid.radius();
            ordered.push_back(&root);
            if(registration.gridInitialized||root.mover)root.sharedQuad=q.create(root.grid,root.position,root.radius);
            else root.sharedBin=b.create(root.grid,root.position,root.radius);
            for(size_t i=0;i<graph.nodes.size();++i)if(auto& mesh=graph.nodes[i]->binding)
                meshes.bind(*mesh,graph.selections.at(graph.model.nodes[i].mesh));
            root.bound=true;
        }
    }
    void refresh(Root& root){
        const auto p=root.grid.owner->worldPosition();const float r=root.grid.radius();
        if(simd::all(p==root.position)&&r==root.radius)return;
        auto move=[&](QuadSphereGrid& grid,QuadSphereGrid::Handle& h){
            if(!h)h=grid.create(root.grid,p,r);
            else {auto update=grid.update(h,p,r);if(!update.unchanged)h=update.handle;}
        };
        move(quad,root.handle);
        if(root.bound){
            if(root.sharedBin)root.sharedBin=sharedBin->update(root.sharedBin,p,r);
            else move(*sharedQuad,root.sharedQuad);
        }
        root.position=p;root.radius=r;
    }
    void synchronize(){
        if(explicitGridUpdates)return;
        for(auto& root:roots){
            demand(!root.bound||(simd::all(root.grid.owner->worldPosition()==root.position)&&root.grid.radius()==root.radius),
                "Moving registered vehicle requires its ordered ObjectManager grid refresh");
            refresh(root);
        }
    }
    void requireBoundSegment(V3 start,V3 end,const std::array<ObjectNode*,3>& excluded){
        if(roots.empty())return;
        synchronize();
        const V3 direction=end-start;
        GridSegmentResults possible;quad.querySegment(start,direction,possible);
        for(auto& root:roots)if(!root.mover){
            // A Bin leaf is a necessary test before an object can be admitted.
            // Parent-node tests may prune it further when actual topology is bound.
            const BinSphereNode leaf{root.position,root.radius,&root.grid};
            queryBinSegment(&leaf,start,direction,possible);
        }
        std::set<GridObject*> members;
        for(const auto& hit:possible)members.insert(hit.object);
        std::string names;
        for(auto& root:roots){
            if(root.bound)continue;
            if(!members.count(&root.grid))continue;
            // A primary IAIObject is its own primary in both detailed and
            // coarse query paths. An unrelated child exclusion is insufficient.
            if(root.definition&&!root.definition->secondary&&
                std::find(excluded.begin(),excluded.end(),root.grid.owner)!=excluded.end())continue;
            if(!names.empty())names+=", ";
            names+=root.graph->model.name;
        }
        if(!names.empty())throw std::runtime_error("Infantry sight ray requires placed vehicle collision culler registration for "+names);
    }
    std::vector<Candidate> candidates(const AiVisionFrustum& full,int side,V3 observer,float limit){
        if(roots.empty())return {};
        synchronize();
        const auto flat=originalAiFlattenedVisionFrustum(full);
        // The original all-visible Quad subtree can accept members without an
        // individual full 3D frustum test. Preserve that branch for post-init roots.
        GridResults inside,partial;
        quad.queryFrustum({flat.planes,flat.transformation->columns[3].y},inside,partial,[](GridObject&){return true;});
        for(auto* object:partial)if(originalGridFrustumContainsSphere(full.planes,object->owner->worldPosition(),object->radius()))inside.push_back(object);
        std::set<const GridObject*> inQuad(inside.begin(),inside.end());
        std::vector<Candidate> result;
        for(auto& root:roots){
            // A missing AI template or a weapon-only name produces no
            // IAIObject. Keep the culler for physical sight rays.
            if(!root.definition)continue;
            auto& object=*root.grid.owner;
            // addToGrid routes an already-initialized manager or object bit 3
            // to Quad. A pre-init root without that bit goes to Bin. This
            // guard checks membership, never presents declaration order as
            // the original combined-culler output order.
            const bool quadHit=inQuad.count(&root.grid);
            const bool pre=root.mover?quadHit:originalGridFrustumContainsSphere(full.planes,root.position,root.radius);
            if(!(pre||quadHit)||!originalAiAcceptSenseObject(root.ai,side,observer,limit))continue;
            result.push_back({root.graph->model.name,&object,pre,quadHit});
        }
        return result;
    }
};
AiServerVehicleSight::AiServerVehicleSight(AiServerPlacedSpawnWorld& p,AiLiveInformationWorld& live,const AiTemplateRegistry& templates)
    :impl_(std::make_unique<Impl>(p,live,templates,p.gridParameters())){}
AiServerVehicleSight::~AiServerVehicleSight()=default;
std::vector<AiServerVehicleSight::Registration> AiServerVehicleSight::establishedOrder(std::function<bool(ObjectNode&)> admits)const{
    demand(bool(admits),"Missing registration owner predicate");
    std::vector<Registration> order;
    // Top-level Object.create lines run before the display update. Object
    // IDs increase at construction, and handleFrameUpdates visits the ID map
    // in ascending order. Nested spawners are created later by that pass.
    for(const auto& root:impl_->roots){
        const auto& model=root.graph->model;const auto& p=model.spawnPlacement;
        if(root.bound||!root.mover||!p||p->parent)continue;
        const auto& d=p->definition;
        if(!d.active||d.delayAtStart||!d.maxSpawned||!d.numberToSpawn||d.useButtonRadius>0)continue;
        const auto target=d.templates.find(p->team);
        if(target==d.templates.end()||target->second!=model.name)continue;
        if(admits(*root.grid.owner))order.push_back({root.grid.owner,false});
    }
    return order; // mover bit forces Quad under either value of the phase byte
}
void AiServerVehicleSight::add(VehicleCollisionGraph& graph){
    impl_->add(graph);
}
void AiServerVehicleSight::remove(VehicleCollisionGraph& graph){
    impl_->remove(graph);
}
void AiServerVehicleSight::refresh(VehicleCollisionGraph& graph){
    impl_->explicitGridUpdates=true;
    auto i=impl_->nodeOwners.find(&graph.nodes.front()->object);
    if(i!=impl_->nodeOwners.end())impl_->refresh(*i->second);
}
void AiServerVehicleSight::requireBoundSegment(V3 a,V3 b,const std::array<ObjectNode*,3>& excluded){
    impl_->requireBoundSegment(a,b,excluded);
}
std::vector<AiServerVehicleSight::Candidate> AiServerVehicleSight::candidates(const AiVisionFrustum& f,int side,V3 p,float limit){
    return impl_->candidates(f,side,p,limit);
}
void AiServerVehicleSight::requireBoundCandidates(const AiVisionFrustum& f,int side,V3 p,float limit){
    const auto visible=candidates(f,side,p,limit);if(visible.empty())return;
    std::string names;
    for(const auto& v:visible){
        if(impl_->nodeOwners.at(v.root)->bound)continue;
        if(!names.empty())names+=", ";
        names+=v.name;
        if(v.beforeGridInit!=v.afterGridInit)names+=v.beforeGridInit?" (pre-init Bin only)":" (post-init Quad only)";
    }
    if(names.empty())return;
    throw std::runtime_error("Infantry sight requires placed vehicle registration and observer-side Information for "+names);
}
void AiServerVehicleSight::bindOrdered(QuadSphereGrid& q,BinSphereGrid& b,const std::vector<Registration>& order,AiSightCollisionBindings& meshes){
    impl_->bindOrdered(q,b,order,meshes);
}
VehicleCollisionGraph* AiServerVehicleSight::lookup(const GridObject& grid)const{
    auto i=impl_->gridOwners.find(&grid);return i==impl_->gridOwners.end()||!i->second->bound?nullptr:i->second->graph;
}
VehicleCollisionGraph* AiServerVehicleSight::lookup(const ObjectNode& node)const{
    auto i=impl_->nodeOwners.find(&node);return i==impl_->nodeOwners.end()||!i->second->bound?nullptr:i->second->graph;
}
}
