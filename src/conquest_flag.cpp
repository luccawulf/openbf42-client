// SPDX-License-Identifier: GPL-3.0-or-later
#include "conquest_flag.hpp"
#include "binary.hpp"
namespace bf {
ConquestFlagModel::Animated::Animated(size_t n,Vfs& v,SoldierVisualPart part,const AnimationStates& states,int initial):
    node(n),state(states,initial),model(v,std::move(part)){}
ConquestFlagModel::ConquestFlagModel(Vfs& v,const VehicleModels& models,const std::string& name,const AnimationStates& states):
    catalog(&models),definition(&models.controlPoints.at(canonical(name))),assets(&v) {
    if(definition->model.nodes.size()>1)firstScale=definition->model.nodes[1].meshScale;
    for(size_t n=0;n<definition->model.nodes.size();++n) {
        const auto& node=definition->model.nodes[n];if(node.type!="animatedbundle")continue;
        demand(node.properties.count("createskeleton")&&node.properties.count("setanimationstate"),"Control-point AnimatedBundle lacks authored skeleton/state");
        SoldierVisualPart part;part.name=node.name;part.type=node.type;part.source=node.source;
        if(!node.standardGeometryFile)part.mesh=node.mesh;
        part.skin=node.animatedSkin;part.skeleton=canonical(node.properties.at("createskeleton"));part.scale=node.meshScale;
        const int state=states.find(node.properties.at("setanimationstate"));demand(state>=0,"Missing control-point animation state");
        animated.push_back(std::make_unique<Animated>(n,v,std::move(part),states,state));
        if(node.standardGeometryFile)animated.back()->rigid=&catalog->meshes.at(node.mesh);
    }
}
void ConquestFlagModel::selectTeam(int team) {
    if(team==currentTeam)return;currentTeam=team;
    if(definition->model.nodes.front().type!="controlpoint"||definition->model.nodes.size()<2||definition->model.nodes[1].type!="animatedbundle")return;
    const auto found=definition->teamGeometry.find(team);firstVisible=found!=definition->teamGeometry.end()&&!found->second.mesh.empty();
    if(!firstVisible)return;const auto& selected=found->second;firstScale=selected.meshScale;
    for(auto& entry:animated)if(entry->node==1){
        const auto& mesh=catalog->meshes.at(selected.mesh);
        // AnimatedBundle::setGeometry (0xc53f8..0xc5440) attaches its existing
        // skeleton only if the new geometry exposes IAnimatedMesh.
        entry->rigid=selected.standardGeometryFile?&mesh:nullptr;
        if(entry->rigid)entry->model.geometry=SkinnedMesh{};
        else entry->model.replaceGeometry(mesh,decodeTrackSkin(assets->read(selected.animatedSkin)));
    }
}
void ConquestFlagModel::updateVisual(float seconds,int team,const AnimationRandom& random) {
    selectTeam(team);draws_.clear();
    for(auto& entry:animated) {
        if(!visible(entry->node))continue;
        entry->state.checkTransitions(random);entry->state.update(seconds,0,random,std::string{});entry->model.update(entry->state);
    }
    for(size_t n=0;n<definition->model.nodes.size();++n) {
        const auto& node=definition->model.nodes[n];if(!visible(n))continue;
        const Mesh* mesh=node.mesh.empty()?nullptr:&catalog->meshes.at(node.mesh);bool dynamic=false;
        for(const auto& entry:animated)if(entry->node==n){
            if(entry->rigid)mesh=entry->rigid;
            else if(!entry->model.geometry.mesh.parts.empty()){mesh=&entry->model.geometry.mesh;dynamic=true;}
            break;
        }
        if(mesh)draws_.push_back({mesh,node.model,n==1?firstScale:node.meshScale,dynamic});
    }
}
bool ConquestFlagModel::visible(size_t index) const {
    if(firstVisible)return true;
    // setGeometry("") sets flag1 on the first child. Original ObjectDrawer
    // prunes its entire disabled subtree, preserving all animation clocks.
    for(int n=int(index);n>=0;n=definition->model.nodes[n].parent)if(n==1)return false;
    return true;
}
}
