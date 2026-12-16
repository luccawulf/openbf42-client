// SPDX-License-Identifier: GPL-3.0-or-later
#include "vehicle_dynamics.hpp"
#include "soldier_terrain.hpp"
#include "vehicle_entry.hpp"
#include "console_reused_float.hpp"
#include "object_initialization.hpp"
#include "passive_vehicle_forces.hpp"
#include <algorithm>
namespace bf {
VehicleDynamics::VehicleDynamics(const VehicleModel& m,const std::map<std::string,Mesh>& meshes,const Terrain& t):graph(m,meshes),engineVisuals(m),
    parameters{-14.729999542236328f,1,0,1,0,V3{0,0,0},V3{1,1,1},{},100},damageTerrain(t) {
    const auto& root=m.nodes.front();
    if(graph.nodes.front()->mobile&&root.properties.count("centerofmassoffset")&&
        !(root.properties.count("haspointphysics")&&root.scalar("haspointphysics")!=0))
        body.angular.centerOfMassOffset=root.vector("centerofmassoffset");
    if(root.properties.count("mass"))parameters.mass=root.scalar("mass");
    if(root.properties.count("drag"))parameters.drag=root.scalar("drag");
    if(root.properties.count("inertiamodifier"))parameters.inertiaModifier=root.vector("inertiamodifier");
    if(root.properties.count("gravitymodifier"))parameters.gravityModifier=root.scalar("gravitymodifier");
    body.linear.position=m.world.columns[3].xyz;
    controlObjectIds=vehicleControlObjectIds(graph);
    std::sort(controlObjectIds.begin(),controlObjectIds.end());
    for(size_t i=0;i<m.nodes.size();++i) {
        if(m.nodes[i].type=="spring")springEffectContacts.try_emplace(i);
        auto p=ArmorParameters::fromNode(m.nodes[i]);if(p.enabled)armor.emplace(i,ArmorState(p));
        if(m.nodes[i].type=="camera"){
            auto& camera=cameraStates.try_emplace(i,m.nodes[i]).first->second;
            if(auto parent=graph.modelIndex.controlOwner(i)){
                const auto& properties=m.nodes[*parent].properties;
                auto override=properties.find("vehiclefov");
                camera.enclosingPcoFov=override==properties.end()?0.f:
                    originalConsoleReusedFloatComponents<1>(override->second,"vehiclefov")[0];
            }
        }
        if(m.nodes[i].type=="playercontrolobject"||m.nodes[i].type=="seatobject")
            submarines.try_emplace(i,SubmarineSettings::load(m.nodes[i]));
    }
    for(auto& entry:armor) {
        const size_t i=entry.first;auto& a=entry.second;
        a.beforePeriodicDamage=[this,i]{armor.at(i).lastHitPlace=-graph.nodes.front()->object.worldPosition();};
        a.message=[this,i](unsigned message) {
            if(message==21) {
                // Spring::handleMessage, during ancestor Armor's message scope.
                for(auto& [n,s]:springs)if(armorFor(n)==&armor.at(i)){s.strength*=.25f;s.damping*=.25f;}
                if(destruction)destruction(i);
            }else if(message==20&&criticalDamage)criticalDamage(i);
        };
    }
}
std::optional<M4> VehicleDynamics::eagleExitPose(size_t owner)const{
    if(!eagleMobileExit)return {};
    const auto station=graph.nodes.at(owner)->object.worldTransform();
    auto forward=station.columns[2].xyz;
    forward.y=0;
    if(simd_length_squared(forward)<1.e-10f)
        forward={-station.columns[0].z,0,station.columns[0].x};
    forward=simd_normalize(forward);
    const V3 right={forward.z,0,-forward.x};
    V3 p=station.columns[3].xyz;
    // 474fab..47502c. Active mobile hulls retain flag 4, and the rear gun has a parent.
    p.y+=4;
    const auto ground=damageTerrain.facetedCollisionSurfaceAt(p.x,p.z).height;
    if(p.y<ground)p.y=ground+.5f;
    return M4{simd_make_float4(right,0),simd::float4{0,1,0,0},simd_make_float4(forward,0),simd_make_float4(p,1)};
}
void VehicleDynamics::integrateRoot(float seconds) {
    auto& root=graph.nodes.front()->object;
    const auto& world=root.worldTransform();
    body.linear.position=world.columns[3].xyz;
    if(beforeRootStep)beforeRootStep(*this,seconds);
    body.update({world.columns[0].xyz,world.columns[1].xyz,world.columns[2].xyz},parameters,seconds,
        [&](V3 p){root.setPhysicsPosition(p);},
        [&](simd::float3x3 rotation){
            for(unsigned i=0;i<3;++i)root.world.columns[i].xyz=rotation.columns[i];
            root.updatePoseFlags(0x00500020);
        },[&]{return graph.physicsBounds(0);},(root.flags&0x04000000)!=0);
}
const VehicleSubmarine* VehicleDynamics::submarineState(size_t owner)const{
    auto found=submarines.find(owner);return found==submarines.end()?nullptr:&found->second;
}
float VehicleDynamics::submarineDepth(size_t owner)const{
    if(!graph.nodes.at(owner)->mobile)return 0;
    if(owner==0)return parameters.immersion;
    auto found=childImmersion.find(owner);return found==childImmersion.end()?0:found->second;
}
float VehicleDynamics::submarineWantedDepth(size_t owner)const{
    // menu::Submarine0x462310..0x4623f8 scans immediate siblings, not a
    // recursive generic component search. First FloatingBundle wins.
    for(auto* child=graph.nodes.at(owner)->object.firstChild;child;child=child->sibling)
        if(child->templateClass==0x9478){
            auto index=graph.findIndex(*child);if(!index)return 0;
            auto* component=const_cast<VehicleDynamics*>(this)->componentFloater(*index);
            return component?-component->waterHeightControl:0;
        }
    return 0;
}
void VehicleDynamics::submarineFrame(float seconds,bool server,
        const std::function<void(size_t,float)>& hullDamage,
        const std::function<void(size_t,float)>& attachedSoldierDamage,
        const std::function<void(float)>& unusedRootFrame){
    if(removed())return;
    for(auto& [index,state]:submarines){
        auto& object=graph.nodes.at(index)->object;
        if(object.flags&1)continue;
        const size_t owner=index;
        state.frame(seconds,object.parent!=nullptr,submarineDepth(index),server,
            [&](float damage){demand(bool(hullDamage),"Missing submarine hull damage owner");hullDamage(owner,damage);},
            [&](float damage){demand(bool(attachedSoldierDamage),"Missing submarine crew damage owner");attachedSoldierDamage(owner,damage);},
            index==0?unusedRootFrame:std::function<void(float)>{});
    }
}
bool VehicleDynamics::allowSubmarineExit(size_t owner)const{
    auto* state=submarineState(owner);if(!state||!state->settings.position)return true;
    auto exit=VehicleExit::load(graph.model.nodes.at(owner));
    exit.position.y=float(double(exit.position.y)+.5);
    const auto pose=originalMatrixMultiply(placementTransform(exit.position,exit.rotation),graph.nodes.at(owner)->object.worldTransform());
    // 0x15590c..0x15591c: water strictly above the exit probe forbids exit.
    return !(damageTerrain.waterLevelAt(pose.columns[3].xyz)>pose.columns[3].y);
}
void VehicleDynamics::resetSubmarineFloaters(size_t owner){
    auto* state=submarineState(owner);if(!state||!state->settings.position)return;
    for(auto* child=graph.nodes.at(owner)->object.firstChild;child;child=child->sibling)
        if(child->templateClass==0x9478)if(auto index=graph.findIndex(*child)){
            auto* component=componentFloater(*index);
            demand(component,"Submarine exit requires its live FloatingBundle");
            component->pitch.angle=0; // Only angle+110 has a floater consumer.
            // Retain sampled input, rate speed and published physics control.
        }
}
void VehicleDynamics::sampleCameraNode(size_t index,const VehicleTurretInput& input,bool freeLook,bool use,bool action){
    auto camera=cameraStates.find(index);if(camera==cameraStates.end())return;
    auto& object=graph.nodes[index]->object;
    if(object.flags&1)return;
    const auto* a=armorFor(index);
    if(camera->second.input(input,freeLook,a&&a->critical,use,action))
        originalSetObjectRelativeTransformation(object,camera->second.relative());
}
void VehicleDynamics::updateCameraNode(size_t index,float dt){
    auto camera=cameraStates.find(index);if(camera==cameraStates.end())return;
    auto& object=graph.nodes[index]->object;
    if(object.flags&1)return;
    if(camera->second.normalUpdate(dt,object.flags,body.linear.velocity,object.parent!=nullptr))
        originalSetObjectRelativeTransformation(object,camera->second.relative());
}
ArmorState* VehicleDynamics::armorFor(size_t index) {
    for(int i=int(index);i>=0;i=graph.model.nodes[i].parent)if(auto it=armor.find(size_t(i));it!=armor.end())return &it->second;
    return nullptr;
}
const ArmorState* VehicleDynamics::armorFor(size_t index) const {return const_cast<VehicleDynamics*>(this)->armorFor(index);}
bool VehicleDynamics::removed() const {auto* a=armorFor(0);return inItemInventory||(a&&a->removed);}
bool VehicleDynamics::destroyed(size_t index) const {auto* a=armorFor(index);return a&&a->destroyed;}
void VehicleDynamics::updateArmor(float seconds) {
    for(auto& entry:armor)updateArmorNode(entry.first,seconds);
}
void VehicleDynamics::updateArmorNode(size_t i,float seconds) {
    if(inItemInventory||!damageMaterials)return;
    auto entry=armor.find(i);
    if(entry==armor.end())return;
    auto& a=entry->second;
    auto& contact=armorContacts[i];auto& node=graph.nodes[i]->object;auto p=node.worldPosition();
    auto surface=damageTerrain.facetedCollisionSurfaceAt(p.x,p.z);
    bool deep=damageTerrain.waterLevelAt(p)>p.y-a.parameters.deepWaterLevel;
    ArmorUpdateInputs input;
    input.upsideDown=armorUpsideDown(node.worldTransform(),node.boundingRadius(graph.context),surface.height,surface.normal,
        contact.lastHeight,contact.collision,body.sleeping());
    input.waterCollision=contact.water||deep;input.deepWater=deep;
    input.retainWreck=i==0&&a.destroyed&&retainingAirborneWreck();
    const bool wasRemoved=a.removed;
    a.update(seconds,input);
    if(!wasRemoved&&a.removed&&armorExpired)armorExpired(i);
    if(!contact.collision)contact.lastHeight=std::max(contact.lastHeight,p.y);
    contact.collision=false;if(!body.sleeping())contact.water=false;
}
bool VehicleDynamics::collision(size_t index,const ObjectContact& contact,uint64_t other,const ArmorParameters* attacker,CollisionDamageSource source,bool) {
    ++collisionNotifications;
    if(auto spring=springEffectContacts.find(index);spring!=springEffectContacts.end())
        spring->second.collision(int(contact.secondMaterial));
    if(collisionOverride)return collisionOverride(index,contact,other);
    auto* a=armorFor(index);if(!damageMaterials||!a)return true;
    if(contact.firstMaterial==37||contact.secondMaterial==37)return true;
    size_t owner=0;for(auto& [i,state]:armor)if(&state==a){owner=i;break;}
    auto& hit=armorContacts[owner];hit.collision=true;a->lastHitMaterial=int(contact.secondMaterial);
    if(contact.secondMaterial==1)hit.water=true;
    if(a->collisions.contains(other)){hit.lastHeight=graph.nodes[index]->object.worldPosition().y;return true;}
    if(collisionSound)collisionSound(contact);
    float damage=other?vehicleCollisionDamage(*damageMaterials,a->parameters,attacker,contact.velocity,contact.normal,contact.secondMaterial,contact.firstMaterial):
        vehicleTerrainCollisionDamage(*damageMaterials,a->parameters,contact.velocity,contact.normal,contact.secondMaterial,contact.firstMaterial);
    if(damage>0){
        const auto place=other||contact.secondMaterial==1?V3{0,0,0}:contact.worldPoint;
        a->lastHitPlace=place-graph.nodes.front()->object.worldPosition();
        a->collisionDamage({index,damage,place,contact.velocity,graph.nodes[index]->mobile?body.linear.velocity:V3{0,0,0},source});
    }
    // SimpleObject adds the exact peer even when material damage is zero.
    a->collisions.add(other);hit.lastHeight=graph.nodes[index]->object.worldPosition().y;
    return true;
}
void VehicleDynamics::gatherNode(size_t index,int sleepiness,const Terrain& terrain,const ContactMaterials& materials,VehicleStaticContacts* localScenery) {
    // StaticResponsePhysics methods are no-ops (0x40ec8,0x40f44,0x40f48).
    if(!graph.nodes[index]->mobile)return;
    auto& root=graph.nodes.front()->object;
        // Each node owns its sleep counter. Children copy the root BEFORE
        // the root decrements: their final contact pass must still occur when
        // the root falls asleep later in the same physics-manager walk.
        if(sleepiness<=0||removed())return;
        auto* fixed=sharedScenery?sharedScenery:localScenery;
        if(fixed&&!(handlesOwnTerrainContacts&&terrain.landscape))fixed->gather(graph,index,body,responses.at(index),responses.at(0),materials,1.f/30,
            [&](const ObjectContact& c,uint64_t other){return collision(index,c,other);},index==0?collisionGroups:0);
        if(soldierContacts)soldierContacts(index,1.f/30);
        auto& responseNode=*graph.nodes[index];
        const auto groups=graph.model.nodes[index].collisionGroups|(index==0?collisionGroups:0);
        if((groups&1u)||handlesOwnTerrainContacts)return;
        auto& node=responseNode.object;auto* points=graph.vertices(index);auto* mesh=graph.resolvedMesh(index);
        if(!points||points->vertices.empty())return;demand(mesh,"Unresolved trial collision geometry");auto world=node.worldTransform();
        // Original checkVsTerrain0x3d008..0x3d418 has no world rectangle
        // gate. HeightMap::getHeight0x305ef4 masks integer coordinates;
        // facetedCollisionSurfaceAt retains that wrapping outside the map.
        // Combat-area damage is a later server check, not a physics wall.
        TerrainBroadPhaseGeometry bounds{mesh->bounds.minimum,mesh->bounds.maximum,world.columns[2].xyz};
        auto gate=soldierTerrainPointGate(0,true,points->vertices.size(),node.worldPosition(),bounds,
            [&](float x,float z){return terrain.facetedCollisionSurfaceAt(x,z).height;});
        TerrainIntersectionMean intersection;
        const auto result=visitVehicleTerrainAndWater(terrain,points->vertices,simd::float3x3{world.columns[0].xyz,world.columns[1].xyz,world.columns[2].xyz},node.worldPosition(),gate,
            [&](V3 p){return rootTangentSpeed(p,root.worldPosition(),body.linear.velocity,body.angular.velocity);},
            [&](const SoldierTerrainContact& c){
                // Terrain callbacks precede contact accumulation; configured
                // live worlds deliver their recovered damage through Armor.
                // checkVsTerrain 0x3d2ec ignores the notification return;
                // the object-pair vertex path does honor its response veto.
                if(c.invokesCollisionCallback)collision(index,{c.vertex,c.worldPoint,c.relativePoint,c.velocity,c.normal,c.bodyMaterial,c.terrainMaterial,c.penetration},0);
                responses.at(index).accumulate(c.relativePoint,c.velocity,c.normal,
                    materials.lookup(c.bodyMaterial).values,materials.lookup(c.terrainMaterial).values,c.penetration,&responses.at(0));
                intersection.add(c.worldPoint);
            });
        contactCount+=result.contacts;
        if(index==0)parameters.immersion=result.immersion;else childImmersion[index]=result.immersion;
        if(result.immersion>0){
            const auto position=node.worldPosition();
            V3 relative{0,terrain.waterLevelAt(position)-position.y,0};
            collision(index,{0,node.worldPosition()+relative,relative,body.linear.velocity,V3{0,1,0},points->vertices.front().material,1,0},0);
        }
        // checkVsTerrain 0x3d508..20 publishes only after the water callback.
        responseNode.terrainIntersectionPoint=intersection.point;
        responseNode.terrainIntersection=intersection.count!=0;
}
void VehicleDynamics::solveNode(size_t index,const ContactMaterials&,CarEngine* engine,const std::function<float(float)>& differentialRPM) {
        if(!graph.nodes[index]->mobile)return;
        const bool rootMobile=graph.nodes.front()->mobile;
        auto& root=graph.nodes.front()->object;
        auto& node=graph.nodes[index]->object;auto& response=responses.at(index);
        if(springs.count(index)) {
            auto correction=response.springCorrection();
            if(simd::any(correction!=V3{0,0,0}))node.setPhysicsPosition(node.worldPosition()+correction);
        } else {
            auto impulse=response.bodyImpulse(30);
            if(simd::any(impulse.positionDelta!=V3{0,0,0})) {
                root.setPhysicsPosition(root.worldPosition()+impulse.positionDelta);body.linear.position=root.worldPosition();
                if(index==0&&node.templateClass==0x9495)
                    response.orientProjectile(node.worldTransform(),[&](const M4& world){node.world=world;node.updatePoseFlags(0x00500020);});
                auto absolutePoint=node.worldPosition()+response.contacts.meanPoint;
                if(rootMobile)body.angular.addAcceleration(body.linear,absolutePoint-root.worldPosition(),impulse.acceleration);
            }
        }
        auto wheelBasis=node.parent?node.parent->worldTransform():node.worldTransform();
        auto* mesh=graph.resolvedMesh(index);
        VehicleResponse::Calls calls;
        calls.nodeSleeping=nodeSleepiness[index]<=0;
        calls.resistance=[&](V3 a){if(rootMobile)body.angular.addAcceleration(body.linear,V3{0,0,0},a);};
        calls.friction=[&](V3 a){if(!rootMobile)return;body.linear.position=root.worldPosition();body.linear.addFriction(node.worldPosition()+response.contacts.meanPoint,a);};
        calls.spin=[&](float angle){
            auto position=node.relativeTransform().columns[3].xyz;
            node.relative=placementTransform(position,V3{0,angle,0});node.updatePoseFlags(0x00500020);
        };
        calls.wake=[&]{if(rootMobile)body.sleepiness=parameters.framesBeforeSleep;};
        std::optional<float> wheelRPM;
        if(differentialRPM)wheelRPM=differentialRPM(node.relativeTransform().columns[3].x);
        response.friction(parameters.gravity,30,rootMobile?body.sleepiness:-1,wheelBasis.columns[2].xyz,wheelBasis.columns[0].xyz,
            springs.count(index)?&mesh->bounds:nullptr,engine,calls,wheelRPM);
}
}
