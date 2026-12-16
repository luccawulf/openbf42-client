// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_infantry_encounter_sight.hpp"
#include "object_world_registry.hpp"
#include "ai_server_vehicle_sight.hpp"
#include "ai_vehicle_sense_objects.hpp"
#include "ai_server_spawn_selection.hpp"
#include "ai_sight_query.hpp"
#include "ai_infantry_cover_scene.hpp"
#include "ai_bot_object_map.hpp"
#include "ai_bot_sense.hpp"
#include "ai_soldier_knowledge.hpp"
#include "server_soldier_actor.hpp"
#include <chrono>
#include "ai_object_declarations.hpp"
#include "ai_template_registry.hpp"
#include "explosion_queries.hpp"
#include "night_lighting.hpp"
#include "soldier_preview.hpp"
#include "vehicle_static_contacts.hpp"

namespace bf {
namespace {
struct CoverDeclaration {
    std::shared_ptr<const AiTemplatePlugin> plugin;
    bool transparent()const{return plugin&&!(double(plugin->cover.value().transparency)<=.1);}
};
void onFoot(SoldierPreview& actor){
    demand(!actor.seated(),"Encounter sight requires an on-foot Soldier");
}
// Each entry follows one live Real generation. Culler handles and object
// identities are distinct from the side-specific Information published by AI.
struct EncounterActors {
    struct Body {
        SoldierPlayerOwner& owner;
        ObjectNode& root;
        CollisionVertexInterface* vertices=nullptr;
        uint32_t generation;
        V3 position{};
        float radius=0;
        GridObject grid;
        BinSphereGrid::Handle bin=nullptr;
        QuadSphereGrid::Handle quad=nullptr;
        AiSenseObject ai;
        AiSenseObjectUnit unit;
        AiSenseTargetUnit targetUnit;
        Body(SoldierPlayerOwner& p,ObjectNode& o,uint32_t h):owner(p),root(o),generation(h){}
    };
    SoldierPlayerOwners& owners;
    SoldierPlayerOwner* local=nullptr;
    ServerSoldierActors& actors;
    AiLiveInformationWorld& live;
    AiSoldierPrimaryWorld& primary;
    AiSoldierKnowledge& knowledge;
    AiBotObjectMap& map;
    AiBotRuntime& manager;
    std::function<double()> time;
    QuadSphereGrid& quad;
    BinSphereGrid& binary;
    AiSightCollisionBindings& collision;
    std::function<const AiSenseTargetInformation*(ObjectNode&,int)> occupiedTarget;
    AiSenseCandidateSortState sort;
    std::map<AiBotRuntimeEntry*,AiBotVisionMemory*> recipientMemories;
    std::map<SoldierPlayerOwner*,AiBotSenseState> scans;
    std::map<ObjectNode*,std::unique_ptr<Body>> bodies;
    std::map<AiSightIdentity,Body*> identities;
    // Dead occupants remain children of their seat until corpse retirement.
    // Sight can traverse them after they leave the active perception grid.
    std::map<ObjectNode*,CollisionVertexInterface*> corpseMeshes;
    EncounterActors(SoldierPlayerOwners& o,ServerSoldierActors& a,AiLiveInformationWorld& l,AiSoldierPrimaryWorld& p,
        AiSoldierKnowledge& k,AiBotObjectMap& m,AiBotRuntime& b,std::function<double()> clock,
        QuadSphereGrid& q,BinSphereGrid& bin,AiSightCollisionBindings& c)
        :owners(o),actors(a),live(l),primary(p),knowledge(k),map(m),manager(b),time(std::move(clock)),quad(q),binary(bin),collision(c){}
    void removeGrid(Body& b){
        if(b.bin){binary.destroy(b.bin);b.bin=nullptr;}
        if(b.quad){quad.destroy(b.quad);b.quad=nullptr;}
    }
    void insertGrid(Body& b){
        if(b.root.flags&ObjectNode::quadMember)b.quad=quad.create(b.grid,b.position,b.radius);
        else b.bin=binary.create(b.grid,b.position,b.radius);
    }
    void remove(Body& b,bool retainCorpse=false){
        removeGrid(b);
        if(retainCorpse)corpseMeshes.emplace(&b.root,b.vertices);
        else collision.erase(b.vertices);
        identities.erase(b.ai.identity);
    }
    ~EncounterActors(){for(auto& entry:bodies)remove(*entry.second);for(auto& entry:corpseMeshes)collision.erase(entry.second);}
    AiBotSenseState& encounterScan(SoldierPlayerOwner& owner){
        demand(owner.bot,"Only a registered bot can scan the encounter");
        auto [it,created]=scans.try_emplace(&owner);
        if(created)it->second.directions.scratch.reserve(256); // BotMain constructor
        return it->second;
    }
    const AiSenseTargetInformation* occupiedTransport(ObjectNode& soldier,int side)const{
        if(!soldier.parent)return nullptr;
        demand(bool(occupiedTarget),"Attached BFSoldier needs its occupied PCO's Information");
        return occupiedTarget(soldier,side);
    }
    Body& add(SoldierPlayerOwner& owner,ObjectNode& node,uint32_t h){
        if(auto old=corpseMeshes.find(&node);old!=corpseMeshes.end()){
            collision.erase(old->second);corpseMeshes.erase(old);
        }
        auto entry=std::make_unique<Body>(owner,node,h);Body& b=*entry;
        b.grid={&node,[&b]{return b.root.boundingRadius({});}};
        b.position=node.worldPosition();b.radius=b.grid.radius();
        if(!owner.soldier()->seated())insertGrid(b);
        b.ai.identity=primary.identity(node);
        b.ai.side=[this,&b]{return live.lookup(b.generation)->side;};
        b.ai.position=[&b]()->const V3&{return b.position;};
        b.ai.information=[this,&b](int side){return knowledge.world().getInformation(b.root,side);};
        b.ai.pluginFlags=[this,&b]{return live.objectPluginFlags(b.root);};
        b.unit.hasExposedSoldier=[this,&b]{return primary.unit(b.root).property(b.generation).hasExposedSoldier;};
        b.unit.isOccupied=[this,&b]{return actors.occupied(b.root);};
        b.unit.occupier=[]()->const AiSenseObject*{throw std::logic_error("Unsupported exposed infantry occupier");};
        b.ai.unit=[&b]{return &b.unit;};
        // Primary Soldier construction validates an empty AI secondary list.
        b.ai.firstChild=b.ai.nextChild=[](uint32_t&)->const AiSenseObject*{return nullptr;};
        b.targetUnit.occupiedObject=[this,&b](int side)->const AiSenseTargetInformation*{
            return occupiedTransport(b.root,side);
        };
        auto* geometry=node.geometry;
        demand(geometry&&geometry->vertices&&geometry->faces&&geometry->vertices->lodCount()==0,
            "Missing infantry collision-skeleton interfaces");
        b.vertices=geometry->vertices;
        collision.bind(*geometry->vertices,{[]{return 0u;},[geometry]{return geometry->faces;}});
        identities.emplace(b.ai.identity,&b);bodies.emplace(&node,std::move(entry));return b;
    }
    void sync(){
        for(auto i=corpseMeshes.begin();i!=corpseMeshes.end();){
            const auto* actor=actors.actor(*i->first);
            if(!actor||actor->state().object.geometry->vertices!=i->second){
                collision.erase(i->second);i=corpseMeshes.erase(i);
            }else ++i;
        }
        // Retire entries before inserting a new life that reuses the same
        // address. Do not dereference the previous root after it is replaced.
        for(auto it=bodies.begin();it!=bodies.end();){
            Body& b=*it->second;auto* s=b.owner.soldier();
            if(!s||!b.owner.player.alive||s->removed()||s->dead()||
                &s->state().object!=it->first||(!s->seated()&&b.owner.controlledObject()&&b.owner.controlledObject()!=it->first)||!live.lookup(b.generation)){
                const auto* retained=actors.actor(b.root);
                remove(b,retained&&retained->dead());it=bodies.erase(it);
            }else ++it;
        }
        auto syncOwner=[this](SoldierPlayerOwner* owner){
            auto* s=owner->soldier();
            if(!s||!owner->player.alive||s->removed()||s->dead()||!actors.actor(s->state().object))return;
            auto& node=s->state().object;if(!s->seated()&&owner->controlledObject()&&owner->controlledObject()!=&node)return;
            const auto* info=live.information(node);if(!info||(!s->seated()&&!info->side))return;
            auto it=bodies.find(&node);if(it==bodies.end()){add(*owner,node,info->handle);return;}
            Body& b=*it->second;auto position=node.worldPosition();const float radius=b.grid.radius();
            if(s->seated()){
                removeGrid(b);b.position=position;b.radius=radius;return;
            }
            if(!b.bin&&!b.quad){b.position=position;b.radius=radius;insertGrid(b);return;}
            if(simd::all(position==b.position)&&radius==b.radius)return;
            b.position=position;b.radius=radius;
            if(b.bin)b.bin=binary.update(b.bin,position,radius);
            else {const auto update=quad.update(b.quad,position,radius);if(!update.unchanged)b.quad=update.handle;}
        };
        for(const auto& owner:owners.records())syncOwner(owner.get());
        if(local)syncOwner(local);
    }
};
}
struct AiInfantryEncounterSight::Impl {
    Vfs& assets;const Scene& scene;const Terrain& terrain;
    VehicleStaticContacts scenery;std::optional<AiTemplateRegistry> localTemplates;const AiTemplateRegistry& templates;
    std::function<float()> uniform;
    CollisionTraversalContext traversal;
    AiSightCollisionBindings collision;
    // Project each flattened mesh back to the authored scene node whose Cover
    // would stop the original ancestor walk. Identity never enters bot memory.
    std::map<const ObjectNode*,const SceneObject*> owners;
    std::map<const GridObject*,const SceneObject*> shapeTemplates;
    std::map<const SceneObject*,CoverDeclaration> declarations;
    AiSightMetadata metadata;
    std::unique_ptr<EncounterActors> infantry;
    std::unique_ptr<AiServerVehicleSight> vehicles;
    std::unique_ptr<AiVehicleSenseObjects> hardware;
    AiInfantryCoverScene coverScene;
    std::unique_ptr<AiSightQueryWorld> query;
    std::map<uint32_t,AiSenseTargetInformation> relatedTargets;
    const AiSenseTargetInformation* related(ObjectNode& node,int side){
        auto& actors=*infantry;
        const auto* vehicle=hardware->object(node);
        auto soldier=actors.bodies.find(&node);
        if(!vehicle&&soldier==actors.bodies.end())return nullptr;
        const auto h=vehicle?vehicle->information(side):soldier->second->ai.information(side);
        const auto* real=actors.live.lookup(h);const auto* known=actors.knowledge.world().lookup(h);
        if(!real&&!known)return nullptr;
        auto& out=relatedTargets[h];
        if(vehicle)hardware->target(out,node,actors.knowledge.world(),h);
        else{
            auto& body=*soldier->second;
            out={&node,[real,known]{return real?real->types:known->types();},body.grid.radius,
                [&body]{return body.root.worldPosition();},[&body]{return &body.targetUnit;}};
        }
        return &out;
    }
    ObjectNode* observedObject(uint32_t h){
        auto& actors=*infantry;
        if(auto* real=actors.live.lookup(h))return real->object;
        auto* known=actors.knowledge.world().lookup(h);return known?&known->object():nullptr;
    }
    AiVisionInformation sightInformation(uint32_t h,ObjectNode& node){
        auto& actors=*infantry;
        return {h,[&actors,h](double t){
            if(auto* own=actors.live.lookup(h))actors.live.updateInformationTime(*own->object,float(t));
            else actors.knowledge.world().setTime(h,t);
        },[&node]{return node.worldTransform();}};
    }
    // Native counterparts of observer/target Information handles used by the
    // sight event. Storage lives through the complete synchronous notification.
    AiVisionRevisitServices notifications(std::function<int()> side,const void* observer,AiBotVisionMemory& observerMemory,
            std::vector<AiEncounterSightContact>* contacts=nullptr){
        auto& actors=*infantry;
        using Views=std::map<uint32_t,AiVisionInformation>;
        auto views=std::make_shared<Views>();
        auto object=[this](uint32_t h){return observedObject(h);};
        auto view=[this,views,object](uint32_t h)->const AiVisionInformation*{
            auto* node=object(h);if(!node)return nullptr;
            auto [entry,inserted]=views->try_emplace(h);
            if(inserted)entry->second=sightInformation(h,*node);
            return &entry->second;
        };
        auto child=[this,object,view](const AiVisionInformation& i,uint32_t& cursor,int side,bool first)->const AiVisionInformation*{
            auto* root=object(i.handle);demand(root,"Sight event lost Information");
            const auto* vehicle=hardware?hardware->object(*root):nullptr;
            if(!vehicle){demand(infantry->primary.identity(*root),"Unregistered sight event hierarchy");return nullptr;}
            auto* next=first?vehicle->firstChild(cursor):vehicle->nextChild(cursor);
            return next?view(next->information(side)):nullptr;
        };
        AiVisionRevisitServices out;out.aiTime=actors.time;out.botSide=std::move(side);out.observerIdentity=observer;
        out.isPrimary=[&actors,object](const auto& i){auto* root=object(i.handle);
            demand(root,"Sight event lost observer");return actors.live.isPrimary(*root);};
        out.parentInformation=[this,object,view](const auto& i,int side)->const AiVisionInformation*{
            auto* root=object(i.handle);demand(root&&hardware,"Secondary sight observer has no vehicle hierarchy");
            auto* seat=hardware->object(*root);demand(seat,"Unregistered secondary sight observer");
            const auto* pos=hardware->identity(seat->identity);
            if(!pos||!pos->primary)return nullptr;
            return view(hardware->object(pos->primary->object)->information(side));
        };
        out.firstChild=[child](const auto& i,uint32_t& n,int s){return child(i,n,s,true);};
        out.nextChild=[child](const auto& i,uint32_t& n,int s){return child(i,n,s,false);};
        out.botForInformation=[this,&actors,object,child,contacts,observer,&observerMemory](const AiVisionInformation& i)->std::optional<AiVisionRevisitBot>{
            auto* root=object(i.handle);if(!root)return {};
            const auto* seat=hardware?hardware->object(*root):nullptr;
            const auto* identity=seat?seat->identity:actors.primary.identity(*root);
            auto* recipient=actors.map.find(identity,actors.manager);if(!recipient)return {};
            auto found=actors.recipientMemories.find(recipient);
            auto* memory=recipient==observer?&observerMemory:
                found!=actors.recipientMemories.end()?found->second:nullptr;
            demand(memory,"Sight recipient lacks its registered BotMain memory");
            return AiVisionRevisitBot{recipient,[&actors,recipient,memory,child,object,contacts](const auto& target,V3 local,uint32_t bone){
                memory->spotted(target,local,bone,{actors.time,recipient->side,
                    [&](uint32_t& cursor,int side){return child(target,cursor,side,true);},
                    [&](uint32_t& cursor,int side){return child(target,cursor,side,false);}});
                if(contacts){
                    auto found=actors.bodies.find(object(target.handle));
                    if(found!=actors.bodies.end())contacts->push_back({&found->second->owner,target.handle,
                        {local,memory->find(target.handle)->worldPoint,bone}});
                }
            }};
        };
        return out;
    }
    std::optional<NightLighting> night;
    bool visibleAtNight(ObjectNode& target,V3 observer)const{
        if(!night||!night->litSight)return true;
        auto& root=target.root();
        if(root.templateClass==0x9493&&night->torchSight.x>0){
            const float distance=root.shoulderTorch?night->torchSight.y:night->torchSight.x;
            return simd_distance_squared(root.worldPosition(),observer)<=distance*distance;
        }
        if(!vehicles)return true;
        auto* graph=vehicles->lookup(root);
        return !graph||night->vehicleVisible(graph->model.name,root.vehicleLamps,root.worldPosition()-observer);
    }
    Impl(Vfs& assets,const Terrain& t,const Scene& scene,std::function<float()> random,const AiTemplateRegistry* shared)
        :assets(assets),scene(scene),terrain(t),scenery(scene,shared?
            originalObjectWorldGridParameters(simd::float2{0,0},simd::float2{t.worldSize,t.worldSize}):
            VehicleStaticContacts::projectedGrid(t.worldSize)),
         localTemplates(shared?std::nullopt:std::optional<AiTemplateRegistry>(std::in_place)),
         templates(shared?*shared:*localTemplates),uniform(std::move(random)){
        const auto profile=t.prefix+"/openbf42/night.lights";
        if(assets.contains(profile))night=NightLighting::load(assets.text(profile));
        demand(bool(uniform),"Encounter sight requires the existing shared random stream");
        if(localTemplates)loadAiObjectDeclarations(assets,*localTemplates);
        std::map<uint64_t,const Instance*> instances;
        for(const auto& instance:scene.instances)instances.emplace(instance.objectId,&instance);
        for(auto& shape:scenery.shapes){
            const auto& instance=*instances.at(shape->objectId);
            collision.bind(*shape->binding,scenery.selections.at(instance.mesh));
            const SceneObject* selected=nullptr;
            demand(instance.sceneObject<scene.objects.size(),"Encounter collision mesh has no scene owner");
            shapeTemplates.emplace(&shape->grid,&scene.objects[instance.sceneObject]);
            for(int i=int(instance.sceneObject);i>=0;i=scene.objects.at(size_t(i)).parent){
                const auto& owner=scene.objects.at(size_t(i));auto name=owner.properties.find("aitemplate");
                if(name==owner.properties.end()||name->second.empty())continue;
                auto where=declarations.find(&owner);
                if(where==declarations.end()){
                    const auto* definition=templates.definition(name->second);
                    // SimpleObject::SimpleObject (0x193b38) skips AIObject
                    // creation when the object-template lookup returns null.
                    // Weapon/Kit fallback cannot supply a sight identity.
                    // Keep this shape bound and continue up its actual ancestry.
                    if(!definition)continue;
                    const auto& cover=definition->plugins[0];
                    demand(!cover||(!cover->retired&&cover->cover.has_value()),"Unresolved authored scenery Cover");
                    where=declarations.emplace(&owner,CoverDeclaration{cover}).first;
                }
                if(!selected||where->second.transparent())selected=&owner;
                if(where->second.transparent())break;
            }
            owners.emplace(&shape->object,selected);
        }
        metadata.objectAi=[this](ObjectNode& node)->std::optional<AiSightIdentity>{
            if(infantry){
                // IObject's AI component survives death along with the corpse,
                // independently of the active sight-grid Body registration.
                if(auto* id=infantry->primary.identity(node))return id;
                for(auto* parent=node.parent;parent;parent=parent->parent)
                    if(infantry->primary.identity(*parent)&&!infantry->live.attached(node))return nullptr;
            }
            if(vehicles&&vehicles->lookup(node)){
                const auto* ai=hardware->object(node);
                return ai?ai->identity:nullptr;
            }
            if(auto found=owners.find(&node);found!=owners.end())return found->second;
            throw std::runtime_error("Sight association missing for template class "+std::to_string(node.templateClass)+
                ", parent "+std::to_string(node.parent?node.parent->templateClass:0)+
                ", root "+std::to_string(node.root().templateClass)+
                ", registered actor "+std::to_string(infantry&&infantry->actors.actor(node)!=nullptr));
        };
        metadata.primary=[this](AiSightIdentity identity)->AiSightIdentity{
            if(hardware)if(auto* pos=hardware->identity(identity))return pos->isPrimary()?pos:pos->primary;
            return identity;
        };
        metadata.coverTransparency=[this](AiSightIdentity id)->std::optional<float>{
            if(infantry)if(auto* root=infantry->primary.objectForIdentity(id)){
                const auto& cover=infantry->primary.definition(*root).plugins[0];
                return cover?std::optional<float>(cover->cover.value().transparency):std::nullopt;
            }
            if(hardware)if(auto* pos=hardware->identity(id)){
                const auto& plugin=pos->definition.plugins[0];
                if(plugin)return plugin->cover.value().transparency;
                return {};
            }
            const auto& cover=declarations.at(static_cast<const SceneObject*>(id));
            if(!cover.plugin)return {};
            return cover.plugin->cover.value().transparency;
        };
        query=std::make_unique<AiSightQueryWorld>(AiSightQueryWorld{terrain,scenery.quad,scenery.binary,traversal,collision,metadata,uniform});
    }
};
AiInfantryEncounterSight::AiInfantryEncounterSight(Vfs& assets,const Terrain& terrain,const Scene& scene,
    std::function<float()> random,const AiTemplateRegistry* shared):impl_(std::make_unique<Impl>(assets,terrain,scene,std::move(random),shared)){}
AiInfantryEncounterSight::~AiInfantryEncounterSight()=default;

void AiInfantryEncounterSight::bindLocalPlayer(SoldierPlayerOwner* p){impl_->infantry->local=p;}
void AiInfantryEncounterSight::bindActors(SoldierPlayerOwners& owners,ServerSoldierActors& actors,AiLiveInformationWorld& live,
    AiSoldierPrimaryWorld& primary,AiSoldierKnowledge& knowledge,AiBotObjectMap& map,AiBotRuntime& manager,std::function<double()> time){
    auto& p=*impl_;
    demand(!p.infantry&&time,"Duplicate/incomplete encounter actor binding");
    p.infantry=std::make_unique<EncounterActors>(owners,actors,live,primary,knowledge,map,manager,std::move(time),
        p.scenery.quad,p.scenery.binary,p.collision);
}
std::vector<AiEncounterSightContact> AiInfantryEncounterSight::discover(SoldierPlayerOwner& player,const M4& camera,float distance,AiBotVisionMemory& memory,
    double budget,std::function<double()> budgetClock){
    auto& p=*impl_;demand(bool(p.infantry),"Missing encounter actor world");auto& actors=*p.infantry;
    actors.sync();std::vector<AiEncounterSightContact> contacts;
    auto* soldier=player.soldier();if(!soldier)return contacts;
    auto self=actors.bodies.find(&soldier->state().object);if(self==actors.bodies.end())return contacts;
    auto& own=*self->second;
    auto* registered=actors.map.find(own.ai.identity,actors.manager);
    demand(&own.owner==&player&&registered,"Observer is not the registered infantry bot");

    const auto* real=actors.live.lookup(own.generation);
    AiVisionInformation ownInfo{own.generation,[&](double t){actors.live.updateInformationTime(own.root,float(t));},
        [&]{return own.root.worldTransform();}};
    AiSenseObserver observer{&ownInfo,&own.root,[real]{return real->types;},[&]()->const V3&{return own.position;}};
    AiBotSenseServices services;services.propagation.observerIdentity=registered;
    if(budgetClock)services.cpuTime=std::move(budgetClock);
    else services.cpuTime=[]{return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();};
    services.aiTime=actors.time;services.currentInformation=[&]{return &observer;};
    services.camera=[&]()->const M4&{return camera;};services.viewDistance=[=]{return distance;};services.botSide=own.ai.side;
    scan(actors.encounterScan(player),budget,memory,actors.sort,std::move(services),&contacts);
    return contacts;
}
const AiTemplateRegistry& AiInfantryEncounterSight::templates() const{return impl_->templates;}
void AiInfantryEncounterSight::bindPlacedVehicles(AiServerPlacedSpawnWorld& world,std::function<AiServerVehiclePositions*(ObjectNode&)> owner,
        const std::vector<AiServerVehicleSight::Registration>* ordered){
    auto& p=*impl_;demand(p.infantry&&!p.vehicles&&owner,"Invalid server visibility binding");
    p.vehicles=std::make_unique<AiServerVehicleSight>(world,p.infantry->live,p.templates);
    p.hardware=std::make_unique<AiVehicleSenseObjects>(world,p.infantry->live);
    p.hardware->bindOccupants([&p](ObjectNode& node)->const AiSenseObject*{
        auto it=p.infantry->bodies.find(&node);
        demand(it!=p.infantry->bodies.end()||!p.infantry->primary.identity(node),"Occupied soldier lost its sight association");
        return it==p.infantry->bodies.end()?nullptr:&it->second->ai;
    },[&p](ObjectNode& node,int side){return p.related(node,side);});
    p.infantry->occupiedTarget=[&p](ObjectNode& soldier,int side)->const AiSenseTargetInformation*{
        auto* pco=p.hardware->controlAncestor(soldier.parent);
        return pco?p.related(*pco,side):nullptr;
    };
    const auto fallback=ordered?std::vector<AiServerVehicleSight::Registration>{}:
        p.vehicles->establishedOrder([&](ObjectNode& root){return owner(root)!=nullptr;});
    const auto& order=ordered?*ordered:fallback;
    p.vehicles->bindOrdered(p.scenery.quad,p.scenery.binary,order,p.collision);
    for(const auto& r:order){
        auto* graph=p.vehicles->lookup(*r.root);
        demand(graph,"Placed sight registration has no collision graph");
        if(auto* ai=owner(*r.root))p.hardware->bind(*graph,*ai);
        else if(auto named=graph->model.nodes.front().properties.find("aitemplate");named!=graph->model.nodes.front().properties.end())
            demand(!p.templates.definition(named->second),"Placed sight registration lost a resolved vehicle AI owner");
    }
}
void AiInfantryEncounterSight::addPlacedVehicle(VehicleCollisionGraph& graph,AiServerVehiclePositions* owner){
    auto& p=*impl_;
    p.vehicles->add(graph);
    auto& root=graph.nodes.front()->object;
    if(!(root.flags&0x200))return;
    p.vehicles->bindOrdered(p.scenery.quad,p.scenery.binary,{{&root,true}},p.collision);
    if(owner)p.hardware->bind(graph,*owner);
}
void AiInfantryEncounterSight::removePlacedVehicle(VehicleCollisionGraph& graph){
    impl_->hardware->remove(graph);
    impl_->vehicles->remove(graph);
    impl_->relatedTargets.clear();
}
void AiInfantryEncounterSight::refreshPlacedVehicle(VehicleCollisionGraph& graph){
    demand(bool(impl_->vehicles),"Vehicle sight grid is not bound");impl_->vehicles->refresh(graph);
}

void AiInfantryEncounterSight::scan(AiBotSenseState& state,double budget,AiBotVisionMemory& memory,AiSenseCandidateSortState& sort,
    AiBotSenseServices services,std::vector<AiEncounterSightContact>* contacts){
    auto& p=*impl_;demand(bool(p.infantry),"Missing infantry visibility world");auto& actors=*p.infantry;
    p.scenery.synchronizeScene();p.scenery.schedule.drain(p.scenery.routing.calls());actors.sync();
    p.relatedTargets.clear();
    struct Resolved {AiVisionInformation sight;AiSenseTargetInformation target;};
    std::map<uint32_t,Resolved> resolved;
    services.queryObjects=[&](const AiVisionFrustum& frustum,int side,V3 origin,float limit,std::vector<const AiSenseObject*>& out){
        if(p.vehicles)p.vehicles->requireBoundCandidates(frustum,side,origin,limit);
        const auto flat=originalAiFlattenedVisionFrustum(frustum);
        AiSenseWorldQueryServices world;
        world.readTemplateName=[&](GridObject& grid){
            auto it=actors.bodies.find(grid.owner);
            if(it!=actors.bodies.end())demand(!actors.actors.definition(*it->second->owner.soldier()).name.empty(),"Missing Soldier template");
            else if(auto* graph=p.vehicles?p.vehicles->lookup(grid):nullptr)
                demand(!graph->model.nodes.at(graph->index(*grid.owner)).name.empty(),"Missing vehicle template");
            else demand(!p.shapeTemplates.at(&grid)->name.empty(),"Missing scene template name");
        };
        world.aiObject=[&](GridObject& grid)->const AiSenseObject*{
            if(p.night&&!p.visibleAtNight(*grid.owner,origin))return nullptr;
            auto it=actors.bodies.find(grid.owner);
            if(it!=actors.bodies.end())return &it->second->ai;
            return p.hardware?p.hardware->object(*grid.owner):nullptr;
        };
        world.absolutePosition=[](GridObject& grid){return grid.owner->worldPosition();};
        originalAiWorldFrustumObjects(p.scenery.binary.root(),p.scenery.quad,frustum.planes,
            {flat.planes,flat.transformation->columns[3].y},side,origin,limit,world,out);
    };
    services.resolveTarget=[&](uint32_t h)->std::optional<AiSenseResolvedTarget>{
        auto* known=actors.knowledge.world().lookup(h);if(!known)return {};
        auto& root=known->object();
        if(p.hardware&&p.hardware->object(root)){
            auto& view=resolved[h];
            view.sight={h,[&,h](double t){actors.knowledge.world().setTime(h,t);},[&root]{return root.worldTransform();}};
            p.hardware->target(view.target,root,actors.knowledge.world(),h);
            return AiSenseResolvedTarget{&view.sight,&view.target};
        }
        auto found=actors.bodies.find(&root);if(found==actors.bodies.end())return {};
        auto& b=*found->second;auto& view=resolved[h];
        view.sight={h,[&,h](double t){actors.knowledge.world().setTime(h,t);},[&b]{return b.root.worldTransform();}};
        view.target={&b.root,[known]{return known->types();},b.grid.radius,[&b]{return b.root.worldPosition();},
            [&b]{return &b.targetUnit;}};
        return AiSenseResolvedTarget{&view.sight,&view.target};
    };
    services.target.targetLod=[&](const AiSenseTargetInformation& info)->std::optional<int>{
        const auto* ai=p.hardware?p.hardware->object(*info.object):nullptr;
        if(!ai)ai=&actors.bodies.at(info.object)->ai;
        auto* bot=actors.map.find(ai->identity,actors.manager);
        if(!bot)return {};
        return bot->lod();
    };
    services.target.botSide=services.botSide;
    services.target.soldierSample=[&](const AiSenseTargetInformation& info,AiSoldierSensePoint& point){
        auto& target=*actors.bodies.at(info.object)->owner.soldier();
        return originalAiRandomSoldierSensePoint(target,info.types(),p.uniform,point);};
    services.target.objectSample=[&](const AiSenseTargetInformation& target,V3 eye,AiSoldierSensePoint& point){
        demand(bool(p.hardware),"Missing vehicle sample world");p.hardware->sample(target,eye,p.traversal,p.uniform,point);
    };
    services.target.collideLine=[&](V3 a,V3 b,const AiSenseTargetExclusions& skip,bool coarse,float scale,bool cover){
        auto objects=skip.objects;if(skip.count<3)objects[2]=nullptr;
        return blocked(a,b,objects,coarse,scale,cover);};
    services.target.debugEnabled=[]{return false;};
    services.propagation=p.notifications(services.botSide,services.propagation.observerIdentity,memory,contacts);
    originalAiSense(state,budget,memory,sort,services);
}

void AiInfantryEncounterSight::reportBlockedGunTarget(AiBotVisionMemory& memory,int side,uint32_t handle){
    // BBPFire2d mode 3 asks BotMain for this record, including the regular
    // Spotted event's child observation timestamps when it did not exist.
    auto* record=memory.find(handle);
    if(!record){
        auto* node=impl_->observedObject(handle);demand(node,"Mounted target lost its Information");
        const auto info=impl_->sightInformation(handle,*node);
        auto events=impl_->notifications([side]{return side;},nullptr,memory);
        memory.spotted(info,V3{},UINT32_MAX,{events.aiTime,events.botSide,
            [&](uint32_t& cursor,int team){return events.firstChild(info,cursor,team);},
            [&](uint32_t& cursor,int team){return events.nextChild(info,cursor,team);}});
        record=memory.find(handle);
    }
    record->field30=-100;record->field28=true;
}
void AiInfantryEncounterSight::bindObserverMemory(AiBotRuntimeEntry& bot,AiBotVisionMemory& memory){
    auto& bindings=impl_->infantry->recipientMemories;
    auto found=bindings.emplace(&bot,&memory);
    demand(found.first->second==&memory,"Bot sight memory changed while its registration is live");
}
void AiInfantryEncounterSight::configureCovers(const SceneAiHierarchies& hierarchy,AiLiveInformationWorld& live,AiEnvironmentGrids& grids,const std::function<double()>& time){
    auto& p=*impl_;p.coverScene.load(p.assets,p.scene,hierarchy,p.templates,live,grids,time);
}
const AiCoverSelectionInformation* AiInfantryEncounterSight::coverInfo(const AiLiveInformation& info){return impl_->coverScene.information(info);}
std::optional<V3> AiInfantryEncounterSight::sampleVehicleCover(uint32_t h,ObjectNode& node){
    auto& p=*impl_;if(!p.hardware||!p.hardware->object(node))return {};
    AiSenseTargetInformation target;p.hardware->target(target,node,p.infantry->knowledge.world(),h);
    AiSoldierSensePoint point;p.hardware->sample(target,{},p.traversal,p.uniform,point);
    return point.world;
}
void AiInfantryEncounterSight::bindCoverSampling(AiInfantryTakeCoverPlanServices& s){impl_->coverScene.bindSampling(s);}
const void* AiInfantryEncounterSight::objectIdentity(ObjectNode& o)const{
    if(impl_->infantry)if(auto* id=impl_->infantry->primary.identity(o))return id;
    if(impl_->hardware)if(auto* vehicle=impl_->hardware->object(o))return vehicle->identity;
    return impl_->coverScene.identity(o);
}
AiSightQueryWorld& AiInfantryEncounterSight::queryWorld(){
    auto& p=*impl_;p.scenery.synchronizeScene();p.scenery.schedule.drain(p.scenery.routing.calls());
    if(p.infantry)p.infantry->sync();
    return *p.query;
}
AiSenseDirectionsState& AiInfantryEncounterSight::directions(SoldierPlayerOwner& player){
    demand(bool(impl_->infantry),"Missing encounter sensing world");auto& actors=*impl_->infantry;actors.sync();
    demand(player.soldier()&&actors.bodies.count(&player.soldier()->state().object),"Missing on-foot observer");
    return actors.encounterScan(player).directions;
}
AiVisionMemoryPassServices AiInfantryEncounterSight::memoryPass(SoldierPlayerOwner& player,AiBotVisionMemory& memory,
    std::function<double()> budgetClock,const AiBotSenseState* retained,
    std::function<const AiLiveInformation*()> currentEquipment,std::function<M4()> playerCamera,AiBotRuntimeEntry* registered){
    auto& p=*impl_;demand(bool(p.infantry),"Missing encounter visibility world");auto& actors=*p.infantry;
    struct Frame{
        ObjectNode* root=nullptr;std::array<ObjectNode*,3> exclusions{};AiVisionInformation observer;
        AiVisionFrustum frustum;V3 eye{};AiVisionRevisitServices notify;
    };
    auto frame=std::make_shared<Frame>();AiVisionMemoryPassServices pass;
    pass.budgetTime=std::move(budgetClock);
    pass.begin=[this,&actors,&player,&memory,frame,retained,currentEquipment=std::move(currentEquipment),playerCamera=std::move(playerCamera),registered]{
        actors.sync();impl_->relatedTargets.clear();demand(player.soldier(),"Unspawned observer cannot revisit targets");
        const auto* current=currentEquipment?currentEquipment():actors.live.information(player.soldier()->state().object);
        demand(current&&current->object,"Vision revisit lost the current equipment generation");
        auto& root=*current->object;frame->root=&root;frame->exclusions={&root,nullptr,nullptr};
        frame->frustum=(retained?*retained:actors.encounterScan(player)).visionFrustum;
        demand(frame->frustum.transformation.has_value(),"Vision revisit before original sense frustum");
        if(playerCamera)frame->eye=playerCamera().columns[3].xyz;
        else{
            onFoot(*player.soldier());
            frame->eye=actors.primary.control(root).cameraTransformation(current->handle).columns[3].xyz;
        }
        frame->observer.handle=current->handle;
        auto* observer=registered?registered:actors.map.find(objectIdentity(root),actors.manager);
        demand(observer,"Vision revisit requires a registered observer");
        frame->notify=impl_->notifications(observer->side,observer,memory);
    };
    pass.visit=[this,&actors,&memory,frame](AiSpottedObject& record){
        const uint32_t h=record.information;auto* k=actors.knowledge.world().lookup(h);if(!k)return false;
        auto& root=k->object();
        const auto* vehicle=impl_->hardware?impl_->hardware->object(root):nullptr;
        const auto id=vehicle?vehicle->identity:actors.primary.identity(root);if(!id)return false;
        if(!impl_->visibleAtNight(root,frame->eye)){
            memory.lostVisibility(h,bool(root.flags&(1u<<25)),actors.time);return true;
        }
        auto lod=[&]()->std::optional<int>{auto* bot=actors.map.find(id,actors.manager);if(bot)return bot->lod();return {};};
        AiSoldierVisionResult result;
        if(vehicle){
            AiSenseTargetInformation target;
            impl_->hardware->target(target,root,actors.knowledge.world(),h);
            AiSenseTargetServices svc;
            svc.objectSample=[this](const auto& t,V3 eye,AiSoldierSensePoint& point){
                impl_->hardware->sample(t,eye,impl_->traversal,impl_->uniform,point);
            };
            svc.collideLine=[this](V3 a,V3 b,const AiSenseTargetExclusions& e,bool coarse,float scale,bool cover){
                return blocked(a,b,e.objects,coarse,scale,cover);
            };
            result=originalAiRecheckObjectVision(target,record,frame->frustum,frame->eye,lod,frame->exclusions,k->observerSide(),svc);
        }else{
            auto* soldier=actors.actors.actor(root);demand(soldier,"Missing Soldier generation for vision revisit");
            AiSoldierVisionServices svc{impl_->uniform,[this](V3 a,V3 b,const auto& excluded,bool coarse,float scale,bool cover){
                return blocked(a,b,excluded,coarse,scale,cover);}};
            result=originalAiRecheckSoldierVision(*soldier,k->types(),record,frame->frustum,frame->eye,*frame->root,lod,
                [&actors,&root,&k,frame]()->ObjectNode*{
                    // A remembered corpse can outlive its active sight-grid entry.
                    const auto* seat=actors.occupiedTransport(root,k->observerSide());
                    if(seat&&seat->unit()&&seat->unit()->hasExposedSoldier())frame->exclusions[2]=seat->object;
                    return frame->exclusions[2];
                },svc);
        }
        if(result.visible){
            AiVisionInformation target{h,[&actors,h](double t){actors.knowledge.world().setTime(h,t);},[&root]{return root.worldTransform();}};
            memory.successfulRevisit(frame->observer,target,result.point.local,result.point.world,result.point.index,frame->notify);
        }else memory.lostVisibility(h,bool(root.flags&(1u<<25)),actors.time);
        return true;
    };
    return pass;
}

bool AiInfantryEncounterSight::blocked(V3 a,V3 b,const std::array<ObjectNode*,3>& excluded,bool coarse,float scale,bool cover){
    auto& p=*impl_;const V3 direction=b-a;
    if(originalExplosionTerrainBlocked(p.terrain,V3{0,0,0},a,direction))return true;
    if(p.vehicles)p.vehicles->requireBoundSegment(a,b,excluded);
    p.scenery.synchronizeScene();
    p.scenery.schedule.drain(p.scenery.routing.calls());
    std::vector<AiSightIdentity> skip;
    if(p.infantry){
        p.infantry->sync();
        for(auto* node:excluded)if(node){
            auto it=p.infantry->bodies.find(node);
            if(it!=p.infantry->bodies.end())skip.push_back(it->second->ai.identity);
            else if(p.hardware)if(auto* ai=p.hardware->object(*node))skip.push_back(ai->identity);
        }
    }
    if(coarse)return originalAiCoarseSightObjects(a,direction,skip,cover,scale,
        p.scenery.quad,p.scenery.binary,p.traversal,p.metadata,p.uniform);
    return originalAiDetailedSightObjects(a,direction,skip,cover,
        p.scenery.quad,p.scenery.binary,p.traversal,p.metadata,p.collision);
}

AiSenseTargetResult AiInfantryEncounterSight::sample(SoldierPreview& observer,SoldierPreview& target,const M4& camera,
    float viewDistance,uint32_t observerTypes,uint32_t targetTypes,int side,std::optional<int> lod){
    onFoot(observer);onFoot(target);
    auto& own=observer.state().object;auto& other=target.state().object;
    const auto origin=own.worldPosition();const auto delta=other.worldPosition()-origin;
    if(!(simd::length_squared(delta)<viewDistance*viewDistance))return {};
    const auto frustum=originalAiVisionFrustum(observerTypes,viewDistance,camera);
    AiSenseTargetContext context;
    context.exclusions.objects[0]=&own;context.camera=&camera;context.frustum=&frustum;context.observerPosition=&origin;
    AiSenseTargetUnit unit;
    unit.occupiedObject=[](int)->const AiSenseTargetInformation*{return nullptr;}; // checked onFoot above
    AiSenseTargetInformation info{&other,[=]{return targetTypes;},[&]{return other.boundingRadius({});},
        [&]{return other.worldPosition();},[&]{return &unit;}};
    AiSenseTargetServices services;
    services.targetLod=[=](const auto&){return lod;};services.botSide=[side]{return side;};
    services.soldierSample=[&](const auto&,AiSoldierSensePoint& point){
        return originalAiRandomSoldierSensePoint(target,targetTypes,impl_->uniform,point);};
    services.collideLine=[this](V3 a,V3 b,const AiSenseTargetExclusions& excluded,bool coarse,float scale,bool cover){
        return blocked(a,b,excluded.objects,coarse,scale,cover);};
    services.debugEnabled=[]{return false;};
    return originalAiSenseTarget(info,context,services);
}
AiSoldierVisionResult AiInfantryEncounterSight::revisit(SoldierPreview& observer,SoldierPreview& target,const M4& camera,
    float viewDistance,uint32_t observerTypes,uint32_t targetTypes,std::optional<int> lod,AiSpottedObject& memory){
    onFoot(observer);onFoot(target);
    const auto frustum=originalAiVisionFrustum(observerTypes,viewDistance,camera);
    AiSoldierVisionServices services{impl_->uniform,[this](V3 a,V3 b,const std::array<ObjectNode*,3>& excluded,bool coarse,float scale,bool cover){
        return blocked(a,b,excluded,coarse,scale,cover);}};
    return originalAiRecheckSoldierVision(target,targetTypes,memory,frustum,camera.columns[3].xyz,observer.state().object,
        [=]{return lod;},[]{return nullptr;},services);
}
}
