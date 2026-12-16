// SPDX-License-Identifier: GPL-3.0-or-later
#include "remote_vehicle_effects180.hpp"
#include "object_effect_owner141.hpp"
#include "object_physics_owner140.hpp"
#include "object_simple_owner136.hpp"
#include "object_spring151.hpp"
#include "object_template_registry.hpp"
#include "object_world_registry.hpp"
#include "particle_effects.hpp"
#include "emitted_object_world.hpp"
#include "soldier_vehicle_contacts.hpp"
#include "vehicle_static_contacts.hpp"

namespace bf {
struct RemoteDebrisPhysics::Impl {
    const Scene& scene;
    const Terrain& terrain;
    const ContactMaterials& materials;
    SoldierVehicleContacts contacts;
    std::unique_ptr<VehicleStaticContacts> scenery;
    std::weak_ptr<EmittedObjectWorld> world;
    Impl(const Scene& map,const Terrain& ground,const ContactMaterials& m):
        scene(map),terrain(ground),materials(m),contacts(ground.worldSize,m){}
    ~Impl(){if(auto w=world.lock())w->disconnectWorld();}
};
RemoteDebrisPhysics::RemoteDebrisPhysics(const Scene& scene,const Terrain& terrain,const ContactMaterials& materials):
    impl_(std::make_unique<Impl>(scene,terrain,materials)){}
RemoteDebrisPhysics::~RemoteDebrisPhysics()=default;
void RemoteDebrisPhysics::bind(ParticleScene& scene){
    auto& s=*impl_;
    auto next=scene.emittedObjectWorld().lock();
    auto previous=s.world.lock();
    if(previous==next)return;
    if(previous)previous->disconnectWorld();
    next->configureWorld(s.terrain,s.materials,s.scenery.get(),&s.contacts);
    s.world=next;
}
void RemoteDebrisPhysics::integrate(ParticleScene& scene,float seconds,float gravity,V3 wind){
    auto& s=*impl_;
    scene.integrateObjects(seconds,gravity,wind);
    auto world=s.world.lock();
    if(!world)return;
    const auto bodies=world->responseBodies();
    if(bodies.empty())return;
    // Most frames have only sprites. Build the static collision projection
    // once, when a locally simulated effect first needs a collision mesh.
    if(!s.scenery)s.scenery=std::make_unique<VehicleStaticContacts>(s.scene,
        originalObjectWorldGridParameters(V2{0,0},V2{s.terrain.worldSize,s.terrain.worldSize}));
    s.scenery->beginFrame();
    s.contacts.beginServerFrame({});
    for(auto* body:bodies){
        body->sharedScenery=s.scenery.get();
        s.scenery->beginVehicle();s.contacts.beginVehicle(*body);
        body->gatherWorld();
    }
    for(auto* body:bodies)body->solveWorld();
    for(auto* body:bodies)body->finishFrame();
}
namespace {
uint64_t effectOwner(uint32_t object){return uint64_t(6)<<60|object;}
bool activeBranch(const ObjectNode& object){
    for(auto* ancestor=&object;ancestor;ancestor=ancestor->parent)
        if(ancestor->destroyed||(ancestor->flags&1))return false;
    return true;
}
}
void RemoteVehicleEffects180::update(const ObjectWorldRegistry& world,const std::function<ObjectSimpleOwner136*(ObjectNode&)>& find,ParticleScene& scene){
    ++tick_;
    for(const auto& [id,node]:world.updateObjects()){
        const bool spring=node->templateClass==0x9481;
        const bool emitter=node->templateClass==0x9475;
        if(!spring&&!emitter&&node->templateClass!=0x9474)continue;
        auto* owner=find(*node);
        if(!owner||!node->parent)continue;
        if(!activeBranch(*node)){
            if(auto* s=owner->spring())s->contacts={};
            if(auto i=weaponStarts_.find(id);i!=weaponStarts_.end()){
                if(auto* source=owner->emitter())i->second={source->starts,tick_};
            }
            continue;
        }
        auto& root=node->root();auto* rootOwner=find(root);
        auto* body=rootOwner&&rootOwner->pco()?rootOwner->dynamicPhysics():nullptr;
        if(emitter){
            const auto* source=owner->emitter();
            if(!source||!source->starts||!source->emittedTemplate||source->fields118to128[0]==0)continue;
            // Only a mounted FireArms owns these starts. The spring, hull and
            // armor paths already present their emitter trees independently.
            auto* parent=node->parent;
            while(parent&&parent->templateClass!=0x9494&&parent->templateClass!=0x9497)parent=parent->parent;
            if(!parent||parent->templateClass!=0x9494)continue;
            const auto key=effectOwner(id);
            auto& start=weaponStarts_[id];start.seen=tick_;
            if(start.serial!=source->starts){
                scene.startSampledEmitter(key,owner->definition()->name,node->worldTransform(),
                    {source->fields118to128[2],source->fields118to128[3],source->fields118to128[4]},
                    *source->field110,*source->field114,source->visibleUntilFrame!=0);
                start.serial=source->starts;
            }else if(!active_.count(id))continue;
            active_[id]=tick_;
            scene.followRigidBody(key,node->worldTransform(),root.worldPosition(),
                body?body->linear.velocity:V3{},body?body->rotationalSpeed:V3{});
            continue;
        }
        if(!body)continue;
        const auto follow=[&](uint32_t object,ObjectNode& effect,const ObjectTemplateDeclaration& definition,bool start){
            auto it=active_.find(object);
            if(it==active_.end()){
                if(!start)return;
                scene.start(effectOwner(object),definition.name,effect.worldTransform(),body->linear.velocity);
                it=active_.emplace(object,tick_).first;
            }
            it->second=tick_;
            scene.followRigidBody(effectOwner(object),effect.worldTransform(),root.worldPosition(),body->linear.velocity,body->rotationalSpeed);
        };
        if(!spring){
            const auto definition=owner->definition();
            if(definition->effect&&definition->effect->minimumDepth>=0)follow(id,*node,*definition,true);
            continue;
        }
        std::optional<int> previous;
        int material=-1;bool absent=false;
        owner->spring()->contacts.update([&](int oldSurface,int surface,bool lost){previous=oldSurface;material=surface;absent=lost;});
        for(auto* child=node->firstChild;child;child=child->sibling){
            if(child->templateClass!=0x9474||child->destroyed)continue;
            auto* childOwner=find(*child);if(!childOwner)continue;
            const auto definition=childOwner->definition();
            if(!definition->effect||definition->effect->minimumDepth>=0)continue;
            const auto object=childOwner->identity()->id;
            const auto message=previous?originalSpringEffectMessage(*previous,material,absent,definition->effect->workOnMaterials):std::optional<bool>{};
            // Omit stopped children from this generation. Their existing detached particles finish normally.
            if(!message||*message)follow(object,*child,*definition,message.value_or(false));
        }
    }
    for(auto i=active_.begin();i!=active_.end();){
        if(i->second==tick_){++i;continue;}
        scene.stop(effectOwner(i->first));i=active_.erase(i);
    }
    for(auto i=weaponStarts_.begin();i!=weaponStarts_.end();){
        if(i->second.seen!=tick_)i=weaponStarts_.erase(i);else ++i;
    }
}
}
