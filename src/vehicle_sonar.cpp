// SPDX-License-Identifier: GPL-3.0-or-later
#include "vehicle_sonar.hpp"
#include "jeep_live.hpp"
#include "gameplay_audio.hpp"
#include <cmath>
#pragma STDC FP_CONTRACT OFF
namespace bf {
namespace {
bool flag(const VehicleNode& node,const char* property) {
    auto it=node.properties.find(property);if(it==node.properties.end())return false;
    auto value=canonical(it->second);if(value=="c_true")return true;if(value=="c_false")return false;
    return node.scalar(property)!=0;
}
}
VehicleSonar VehicleSonar::load(const VehicleNode& node) {
    demand(node.type=="sonarobject","Expected original SonarObject");
    VehicleSonar out;
    if(node.properties.count("detectionradius"))out.radius=node.scalar("detectionradius");
    out.scanForEnemySonars=flag(node,"scanforenemysonars");out.radarMode=flag(node,"enableradarmode");
    // The original setter stores its float without clipping. Refuse malformed
    // radii at the native grid boundary; do not silently tune authored values.
    demand(out.radius>0&&std::isfinite(out.radius),("Invalid SonarObject detection radius: "+node.source).c_str());
    return out;
}
CollisionCandidateRequest VehicleSonar::candidateRequest(V3 position) const {
    return {CollisionCandidateRequest::Kind::Sphere,position,V3{0,0,0},radius,0x02000000};
}
std::optional<float> VehicleSonar::sense(V3 origin,V3 target,bool ownArmor) const {
    if(!ownArmor)return {};
    const float dy=origin.y-target.y,dx=origin.x-target.x,dz=origin.z-target.z;
    if(radarMode?dy>0:dy<0)return {};
    const float squared=radius*radius;
    // 0x15ee6c..15ee80 starts with cleared Y^2, then X and Z single FMAs.
    const float horizontal=std::fma(dz,dz,std::fma(dx,dx,0.f));
    if(horizontal>squared)return {};
    if(radarMode?(dy*dy>squared):(dy>radius))return {};
    // Preserve the signed vertical weighting. Radar targets above the sensor
    // can exceed one; any renderer saturation belongs to the original caller.
    return 1.f-dy/radius;
}
void VehicleSonarState::update(V3 source,float seconds,const std::function<void(const EchoVisitor&)>& scan,
        const std::function<void(std::optional<float>)>& play){
    if(timeUntilPing>0){
        timeUntilPing-=seconds;
        if(timeUntilPing<=0){timeUntilPing=0;play({});}
    }
    if(!definition->scanForEnemySonars)return;
    timeUntilEnemyScan-=seconds;
    if(timeUntilEnemyScan>0)return;
    scan([&](V3 target){
        const auto d=source-target;
        const float square=std::fma(d.z,d.z,std::fma(d.x,d.x,0.f));
        const float r=definition->radius;
        if(square>r*r)return;
        const float fraction=float(std::sqrt(double(square)))/r;
        const float delay=std::max(.4f,2.f*fraction);
        if(timeUntilPing!=0&&delay>=timeUntilPing)return;
        timeUntilPing=delay;play(std::max(.1f,fraction));
    });
    timeUntilEnemyScan=.1f;
}
ObjectNode* firstObjectSonar(ObjectNode& node,const CollisionTraversalContext& context){
    for(auto* child=node.child(context);child;child=child->sibling){
        if(child->templateClass==0xc4c9)return child;
        if(auto* nested=firstObjectSonar(*child,context))return nested;
    }
    return nullptr;
}
ObjectNode* firstStationChild(ObjectNode& control,const CollisionTraversalContext& context,uint32_t templateClass) {
    std::function<ObjectNode*(ObjectNode*)> find=[&](ObjectNode* node)->ObjectNode* {
        if(!node)return nullptr;
        if(!(node->flags&1)) {
            if(node->templateClass==playerControlTemplateClass)return nullptr;
            if(node->templateClass==templateClass)return node;
        }
        if(auto* found=find(node->sibling))return found;
        return node->flags&1?nullptr:find(node->child(context));
    };
    return find(control.child(context));
}
ObjectNode* vehicleSeatSonar(ObjectNode& control,const CollisionTraversalContext& context){
    return firstStationChild(control,context,0xc4c9);
}
std::optional<M4> JeepLiveWorld::sonarSoundPose(uint64_t owner)const{
    if((owner>>60)!=7)return {};
    auto i=vehicleSonars.find(uint32_t(owner));if(i==vehicleSonars.end())return {};
    const auto& body=*bodies[i->second.model];
    if(body.removed())return {};
    return body.graph.nodes[i->second.node]->object.worldTransform();
}
void JeepLiveWorld::updateVehicleSonars(float dt){
    const auto vehicle=drivenModel(),station=occupiedControlNode();
    if(activeVehicleSonars.empty()||!vehicle||!station)return;
    auto& localGraph=bodies[*vehicle]->graph;
    const auto& position=localGraph.model.nodes[*station];
    if(!flag(position,"subpos")&&!flag(position,"sonarpos"))return;
    for(auto id:activeVehicleSonars){
        auto& data=vehicleSonars.at(id);auto& body=*bodies[data.model];
        auto& graph=body.graph;auto& node=graph.nodes[data.node]->object;
        if(body.removed()||(node.flags&1))continue;
        const auto source=node.worldPosition();
        data.state.update(source,dt,[&](const VehicleSonarState::EchoVisitor& answer){
            const auto team=graph.nodes.front()->object.templateClass==0xc4c2?vehicleRootTeam(body):-1;
            collisions.anyRootCandidate(data.definition.candidateRequest(source),[&](VehicleDynamics& target){
                if(&target==&body||!target.armor.count(0))return false;
                auto& other=target.graph;auto* sensor=firstObjectSonar(other.nodes.front()->object,other.context);
                if(!sensor||(sensor->flags&0x1001)!=0x1000)return false;
                const auto binding=vehicleIdentities.find(sensor);if(binding==vehicleIdentities.end())return false;
                const auto found=vehicleSonars.find(binding->second.id);
                if(found==vehicleSonars.end()||found->second.definition.scanForEnemySonars)return false;
                if(other.nodes.front()->object.templateClass==0xc4c2&&vehicleRootTeam(target)==team)return false;
                answer(sensor->worldPosition());return false;
            });
        },[&](std::optional<float> modifier){
            if(modifier)data.modifier=*modifier;
            if(!weaponSound)return;
            for(const auto& script:graph.model.nodes[data.node].soundScripts){
                GameplaySoundEvent event;event.owner=(uint64_t{7}<<60)|id;event.performance=script;
                event.pose=node.worldTransform();event.position=source;event.controls.engine=data.modifier;
                weaponSound(event);
            }
        });
    }
}
VehicleRadarInput vehicleRadarInput(JeepLiveWorld& world) {
    VehicleRadarInput out;
    auto model=world.drivenModel(),owner=world.occupiedControlNode();
    if(!model||!owner)return out;
    auto& body=world.dynamics(*model);auto& graph=body.graph;
    if(!flag(graph.model.nodes.at(*owner),"sonarpos"))return out;
    auto& control=graph.nodes.at(*owner)->object;
    out.enabled=true;out.controlledPosition=control.worldPosition();
    demand(world.objectIdentities,"Radar requires the shared ObjectManager identity registry");
    out.registeredPosition=[registry=world.objectIdentities](uint32_t id)->std::optional<V3> {
        if(auto* object=registry->registeredObject(id))return object->worldPosition();
        return {};
    };
    auto controlIdentity=world.vehicleIdentities.find(&control);
    demand(controlIdentity!=world.vehicleIdentities.end(),"Radar control object lacks its ObjectManager identity");
    out.controlledId=controlIdentity->second.id;
    auto* sensor=vehicleSeatSonar(control,graph.context);if(!sensor)return out;
    auto settings=VehicleSonar::load(graph.model.nodes.at(graph.index(*sensor)));
    auto position=sensor->worldPosition();
    auto accept=[&](ObjectNode& target,bool ownArmor) {
        if(target.parent||&target==&control||!settings.sense(position,target.worldPosition(),ownArmor))return;
        // A queued grid refresh can still expose a retired object. Only
        // currently registered contacts can be resolved by subsequent paints.
        if(auto id=world.objectIdentities->registeredId(target))
            out.sensed.push_back({*id,target.worldPosition()});
    };
    world.collisions.anyRootCandidate(settings.candidateRequest(position),[&](VehicleDynamics& target) {
        accept(target.graph.nodes.front()->object,target.armor.count(0)!=0);return false;
    });
    for(auto* soldier:world.collisions.soldierRootsInSphere(position,settings.radius))
        accept(soldier->state().object,soldier->obstacleArmor()!=nullptr);
    return out;
}
}
