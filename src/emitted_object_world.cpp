// SPDX-License-Identifier: GPL-3.0-or-later
#include "emitted_object_world.hpp"
#include "passive_vehicle_physics.hpp"
#include "soldier_vehicle_contacts.hpp"
#include <set>
#include <algorithm>
namespace bf {
namespace {
EmittedObjectDefinition loadDefinition(const VehicleModel& model,const std::function<const Mesh&(const std::string&)>& meshFor) {
    demand(!model.nodes.empty(),"Emitted object has no root");const auto& node=model.nodes.front();
    demand(node.type=="simpleobject"||node.type=="bundle","Unsupported ordinary emitted object class");
    static const auto admitted=[]{
        std::set<std::string> keys={"destroyed","hasmobilephysics","hasresponsephysics","hascollisionphysics","hasarmor",
            "mass","drag","gravitymodifier","inertiamodifier","sinkintolandafterdeathspeed","timetostartfadeafterdeath",
            "fadeattimetoliveafterdeath","hitpoints","maxhitpoints","damagefromwater","damagefromdeepwater","deepwaterdamagedelay","deepwaterlevel",
            "hplostwhiledamagefromdeepwater","explosionmaterial","saveinseparatefile","startoneffects","createinvisible"};
        for(const auto& property:armorScalarProperties)keys.insert(property.name);
        return keys;
    }();
    for(const auto& part:model.nodes){
        if(part.type=="effectbundle"||part.type=="emitter")continue; // ParticleScene owns their update and emission.
        demand(part.type=="simpleobject"||part.type=="bundle",("Unsupported emitted object descendant class: "+part.type).c_str());
        for(const auto& [key,value]:part.properties){
            (void)value;
            demand(admitted.count(key),("Unrecovered emitted object property "+part.name+"."+key).c_str());
        }
        if(part.parent>=0){
            demand(!part.properties.count("hasarmor")||part.scalar("hasarmor")==0,("Emitted descendant has independent Armor: "+part.name).c_str());
            demand(!part.properties.count("destroyed")||part.scalar("destroyed")==0,("Emitted descendant has independent death clock: "+part.name).c_str());
        }
    }
    auto scalar=[&](const char* key,float fallback){return node.properties.count(key)?node.scalar(key):fallback;};
    demand(scalar("destroyed",0)==1&&scalar("hasmobilephysics",0)==1,"Emitted object requires authored destroyed mobile root");
    const auto armor=ArmorParameters::fromNode(node);
    demand(!armor.enabled||armor.hitpoints==0,("Emitted object with live Armor requires an active damage owner: "+node.name).c_str());
    // SimpleObjectTemplate0x199e50: mass1, drag0, inertia1, gravity1. The
    // physics manager's 100-frame sleep budget is shared with vehicle roots.
    const auto& mesh=meshFor(node.mesh);
    EmittedObjectDefinition out;out.name=model.name;out.mesh=node.mesh;out.scale=node.meshScale;
    out.physics={-14.729999542236328f,scalar("gravitymodifier",1),scalar("drag",0),scalar("mass",1),0,
        V3{0,0,0},node.properties.count("inertiamodifier")?node.vector("inertiamodifier"):V3{1,1,1},mesh.bounds.rescaled(node.meshScale,node.meshScale),100};
    out.lifetime=scalar("timetoliveafterdeath",10);out.fadeStart=scalar("timetostartfadeafterdeath",8);out.fade=scalar("fadeattimetoliveafterdeath",1)!=0;
    out.model=model;out.model.updateTransforms();
    out.collision=std::any_of(model.nodes.begin(),model.nodes.end(),[](const auto& part){
        return part.properties.count("hascollisionphysics")&&part.scalar("hascollisionphysics")!=0;
    });
    if(out.collision)for(const auto& part:model.nodes)
        if(!part.mesh.empty()&&!out.meshes.count(part.mesh))out.meshes.emplace(part.mesh,meshFor(part.mesh));
    return out;
}
}
EmittedObjectDefinition EmittedObjectDefinition::load(const VehicleModel& model,const Mesh& mesh){
    return loadDefinition(model,[&](const std::string& name)->const Mesh&{
        demand(name==model.nodes.front().mesh,("More than one mesh needed for emitted object "+model.name).c_str());return mesh;
    });
}
EmittedObjectDefinition EmittedObjectDefinition::load(const VehicleModel& model,const std::map<std::string,Mesh>& meshes){
    return loadDefinition(model,[&](const std::string& name)->const Mesh&{return meshes.at(name);});
}
EmittedObjectWorld::Object::~Object(){
    if(registry)registry->unregisterObject(rootIdentity);
}
EmittedObjectMotion EmittedObjectWorld::Object::motion() const{
    if(collisionBody)return {collisionBody->graph.nodes.front()->object.worldTransform(),collisionBody->body.linear.velocity,collisionBody->body.angular.velocity};
    return {world,body.linear.velocity,body.angular.velocity};
}
std::optional<EmittedObjectMotion> EmittedObjectWorld::findMotion(uint64_t id)const{
    auto it=objects.find(id);if(it==objects.end())return {};return it->second->motion();
}
EmittedObjectWorld::EmittedObjectWorld()=default;
EmittedObjectWorld::~EmittedObjectWorld(){clear();}
void EmittedObjectWorld::configureWorld(const Terrain& t,const ContactMaterials& m,VehicleStaticContacts* s,SoldierVehicleContacts* v){
    demand(objects.empty(),"Configure emitted object world before activation");terrain=&t;materials=&m;scenery=s;vehicles=v;
}
void EmittedObjectWorld::bindIdentities(ObjectIdentityRegistry* ids){
    demand(objects.empty()||ids==identities,"Cannot replace the registry of active emitted objects");
    identities=ids;
}
void EmittedObjectWorld::disconnectWorld(){clear();identities=nullptr;terrain=nullptr;materials=nullptr;scenery=nullptr;vehicles=nullptr;}
void EmittedObjectWorld::remove(Object& object){if(vehicles&&object.collisionBody)vehicles->remove(object.collisionBody->graph);}
void EmittedObjectWorld::clear(){for(auto& [id,object]:objects)remove(*object);objects.clear();}
uint64_t EmittedObjectWorld::spawn(const EmittedObjectDefinition& definition,M4 pose,V3 velocity,V3 angular) {
    auto item=std::make_unique<Object>();auto& object=*item;
    object.definition=&definition;object.world=pose;object.remaining=definition.lifetime;object.body.linear.position=pose.columns[3].xyz;
    object.body.linear.velocity=velocity;object.body.angular.velocity=angular;
    if(definition.collision){
        demand(terrain&&materials,"Collidable emitted object requires the shared world contact provider");
        object.model=definition.model;object.model.world=pose;object.model.spawnPlacement.reset();
        // SimpleObjectTemplate inherits mass1. The shared contact registry
        // reads the resolved template mass rather than inventing its own.
        object.model.nodes.front().properties.try_emplace("mass","1");
        object.collisionBody=std::make_unique<PassiveVehiclePhysics>(object.model,definition.meshes,*terrain,*materials);
        auto& body=*object.collisionBody;body.body.linear.velocity=velocity;body.body.angular.velocity=angular;body.sharedScenery=scenery;
        body.soldierContacts=[this,p=&body](size_t node,float seconds){if(vehicles)vehicles->gatherVehicle(*p,node,seconds);};
    }
    // ArmorTemplate creates the component, then sets the initial HP before
    // installing explosion parameters. A born-destroyed zero-HP part must
    // have its dead Armor state without a second death blast at creation.
    const auto armorSettings=ArmorParameters::fromNode(definition.model.nodes.front());
    if(armorSettings.enabled){
        if(!object.collisionBody)object.independentArmor=std::make_unique<ArmorState>(armorSettings);
        auto* armor=object.collisionBody?object.collisionBody->armorFor(0):object.independentArmor.get();
        armor->setHitpoints(armorSettings.hitpoints);
    }
    // The emitter handle is scene-local. Publish an independent ObjectManager
    // ID before collision queries can return this root, even for dead Armor.
    if(vehicles&&object.collisionBody&&identities){
        object.rootIdentity.object=&object.collisionBody->graph.nodes.front()->object;
        identities->constructIdentity(object.rootIdentity);
        object.registry=identities;
    }
    demand(nextId!=0,"Emitted object identity exhausted");
    const uint64_t id=nextId++;
    objects.emplace(id,std::move(item));
    if(vehicles&&object.collisionBody){
        try{vehicles->add(object.collisionBody->graph,object.collisionBody.get());}
        catch(...){objects.erase(id);throw;}
    }
    return id;
}
void EmittedObjectWorld::updateNormal(float dt) {
    // SimpleObject::handleUpdate0x194c38, independent of an Armor component.
    // Creation copies destroyed and TTL; first normal visit only arms death.
    for(auto& [id,item]:objects){auto& object=*item;
        auto* armor=object.collisionBody?object.collisionBody->armorFor(0):object.independentArmor.get();
        if(armor){
            armor->update(dt);
            object.removed=armor->removed;object.alpha=armor->opacity;continue;
        }
        if(!object.deathObserved){object.deathObserved=true;continue;}
        if(object.remaining<0){object.removed=true;continue;}
        object.remaining-=dt;if(object.remaining<0){object.removed=true;continue;}
        const auto& definition=*object.definition;float span=definition.lifetime-definition.fadeStart;
        if(definition.fade&&object.remaining<span){float fraction=object.remaining/span;
            if(fraction>0)object.alpha=uint8_t(int(255.f*std::min(fraction,1.f))&255);}
    }
    for(auto it=objects.begin();it!=objects.end();){
        if(it->second->removed){remove(*it->second);it=objects.erase(it);}
        else ++it;
    }
}
void EmittedObjectWorld::integrate(float dt,float gravity,V3 wind) {
    for(auto i=objects.rbegin();i!=objects.rend();++i){auto& object=*i->second;
        if(object.collisionBody){demand(dt==1.f/30,"Emitted collision physics requires the original fixed world step");
            object.collisionBody->parameters.gravity=gravity;object.collisionBody->parameters.wind=wind;object.collisionBody->integrate(false);continue;}
        auto parameters=object.definition->physics;parameters.gravity=gravity;parameters.wind=wind;
        object.body.update({object.world.columns[0].xyz,object.world.columns[1].xyz,object.world.columns[2].xyz},parameters,dt,
            [&](V3 position){object.world.columns[3]={position.x,position.y,position.z,1};},
            [&](simd::float3x3 rotation){for(unsigned axis=0;axis<3;++axis)object.world.columns[axis].xyz=rotation.columns[axis];});
    }
}
std::vector<VehicleDynamics*> EmittedObjectWorld::responseBodies()const{
    std::vector<VehicleDynamics*> out;for(const auto& [id,object]:objects)if(object->collisionBody)out.push_back(object->collisionBody.get());return out;
}
void EmittedObjectWorld::gatherWorld(){for(auto* body:responseBodies()){
    if(scenery)scenery->beginVehicle();if(vehicles)vehicles->beginVehicle(*body);body->gatherWorld();
}}
void EmittedObjectWorld::solveWorld(){for(auto* body:responseBodies())body->solveWorld();finishFrame();}
void EmittedObjectWorld::finishFrame(){for(auto* body:responseBodies())body->finishFrame();}
std::vector<EmittedObjectVisual> EmittedObjectWorld::visuals()const {
    std::vector<EmittedObjectVisual> result;result.reserve(objects.size());
    for(const auto& [id,item]:objects){const auto& object=*item;
        const auto& nodes=object.definition->model.nodes;
        for(size_t i=0;i<nodes.size();++i){
            const auto& part=nodes[i];if(part.mesh.empty()||!part.initiallyVisible())continue;
            const auto world=object.collisionBody?object.collisionBody->graph.nodes[i]->object.worldTransform():
                originalMatrixMultiply(part.model,object.world);
            // SimpleObject::handleUpdate writes StandardMesh opacity on its
            // own root. Plain child meshes stay at their own opacity.
            result.push_back({part.mesh,world,part.meshScale,i==0?object.alpha:uint8_t(255)});
        }
    }
    return result;
}
}
