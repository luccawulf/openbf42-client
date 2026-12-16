// SPDX-License-Identifier: GPL-3.0-or-later
#include "conquest_object.hpp"
namespace bf {
ConquestFlagObject::ConquestFlagObject(const VehicleModels& c,const ConquestControlPointDefinition& point,int team):
    ConquestFlagObject(c,point.name,placementTransform(point.position,V3{0,0,0}),team){}
ConquestFlagObject::ConquestFlagObject(const VehicleModels& c,const std::string& name,M4 pose,int team):
    catalog(c),definition(c.controlPoints.at(canonical(name))),model_(definition.model) {
    model_.world=pose;
    demand(!model_.nodes.empty(),"Missing flag pole hierarchy");
    const auto base=model_.nodes.front().type=="flagbase";
    demand(base||model_.nodes.front().type=="controlpoint","Invalid flag pole hierarchy");
    for(const auto& node:model_.nodes) {
        const auto enabled=[&](const char* key){return node.properties.count(key)&&node.scalar(key)!=0;};
        demand(!enabled("hasmobilephysics")&&!enabled("hasrotationalphysics"),"Unrecovered mobile ControlPoint hierarchy");
    }
    graph_=std::make_unique<VehicleCollisionGraph>(model_,catalog.meshes);
    // Class getter0x81d5fc reads CID0x94a5; registration and collision bits
    // are distinct from the constructor's hidden-root render bit2.
    auto& root=graph_->nodes.front()->object;
    if(!base){root.templateClass=0x94a5;root.flags|=0x800;}
    selectTeam(team);
}
void ConquestFlagObject::selectTeam(int team) {
    if(team==team_)return;team_=team;
    if(model_.nodes.size()<2||model_.nodes[1].type!="animatedbundle")return;
    auto& child=graph_->nodes[1]->object;
    const auto selected=definition.teamGeometry.find(team);
    if(selected==definition.teamGeometry.end()||selected->second.mesh.empty()) {
        // AnimatedBundle::setGeometry("") disables without freeing geometry,
        // skeleton, animation state, sound, or removing the owning pole.
        child.updateFlags(1);return;
    }
    child.updateFlags(0,1);
    auto& node=model_.nodes[1];node.mesh=selected->second.mesh;node.meshScale=selected->second.meshScale;node.animatedSkin=selected->second.animatedSkin;
    graph_->refreshGeometry(1,catalog.meshes);
}
ConquestFlagSoundCatalog ConquestFlagSoundCatalog::load(Vfs& v,const VehicleModels& models,const ConquestCatalog& points,GameplaySoundBank& bank) {
    ConquestFlagSoundCatalog result;uint64_t owner=0xa700000000000000ULL;
    for(size_t p=0;p<points.points.size();++p) {
        const auto& point=points.points[p];const auto& model=models.controlPoints.at(canonical(point.name)).model;
        const auto world=placementTransform(point.position,V3{0,0,0});
        for(size_t n=0;n<model.nodes.size();++n)for(const auto& script:model.nodes[n].soundScripts) {
            try {bank.load(v,script,"");result.objects.push_back({++owner,p,n,script,originalMatrixMultiply(model.nodes[n].model,world)});}
            catch(const std::exception& e){result.issues.push_back(model.nodes[n].source+":"+std::to_string(model.nodes[n].sourceLine)+": "+e.what());}
        }
    }
    return result;
}
void ConquestFlagSounds::initialize(GameplaySoundScene& audio) {
    if(initialized)return;initialized=true;
    for(const auto& b:catalog.objects){GameplaySoundEvent event;event.owner=b.owner;event.performance=b.performance;event.pose=b.pose;event.position=b.pose.columns[3].xyz;audio.event(event);}
}
void ConquestFlagSounds::stop(GameplaySoundScene& audio) {
    if(!initialized)return;initialized=false;
    for(const auto& b:catalog.objects){GameplaySoundEvent event;event.owner=b.owner;event.performance=b.performance;event.stop=true;audio.event(event);}
}
}
