// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_real_positions.hpp"
#include <iostream>
namespace bf {
AiRealPositions::AiRealPositions(VehicleCollisionGraph& graph):graph_(graph){}
void AiRealPositions::bind(ObjectNode& object,const AiTemplateDefinition& definition){
    demand(graph_.findIndex(object).has_value(),"AI position component belongs to a different live graph");
    demand(originalAiObjectClass(definition)!=AiObjectClass::SecondaryShared,
        "SecondaryShared vehicle AI requires the original shared secondary binding");
    auto position=std::make_unique<Position>(Position{object,definition,originalAiObjectClass(definition),nullptr,{}});
    demand(positions_.emplace(&object,std::move(position)).second,"Duplicate vehicle AI position identity");
}
void AiRealPositions::bindVehicleDeclarations(const AiTemplateRegistry& templates,const AiWeaponTemplateRegistry& weapons){
    for(size_t i=0;i<graph_.nodes.size();++i){
        const auto& node=graph_.model.nodes[i];auto entry=node.properties.find("aitemplate");
        if(entry==node.properties.end()||entry->second.empty())continue;
        const auto* declaration=templates.definition(entry->second);
        if(!declaration){
            // SimpleObject construction tries AITemplate first, then
            // WeaponTemplate. An IWeapon is not an AIObject position.
            if(weapons.named(entry->second))continue;
            // SimpleObject0x193b34..0x193c1c continues construction when
            // neither manager resolves the authored name. This never invents
            // a replacement AI position or renames the weapon declaration.
            auto warning=node.source+":"+std::to_string(node.sourceLine)+": "+node.name+
                ": AI name absent from executed declarations: "+entry->second+"; retaining object without AI position/IWeapon";
            unresolvedDeclarations_.push_back(warning);std::cerr<<"Vehicle AI declaration warning: "<<warning<<'\n';
            continue;
        }
        bind(graph_.nodes[i]->object,*declaration);
    }
}
AiRealPositions::Position* AiRealPositions::find(ObjectNode& object)const{
    const auto found=positions_.find(&object);return found==positions_.end()?nullptr:found->second.get();
}
void AiRealPositions::visit(Position& primary,ObjectNode* node,unsigned depth){
    if(!node)return;
    demand(depth<4096,"Native guard: AI position traversal exceeds admitted graph depth");
    if(auto* item=find(*node)){
        if(item->isPrimary())return;
        item->primary=&primary;primary.secondaries.push_back(item);
    }else demand(graph_.findIndex(*node).has_value(),"AI traversal reached an external object without a component binding");
    visit(primary,node->sibling,depth+1);
    visit(primary,node->child(graph_.context),depth+1);
}
void AiRealPositions::registerSecondaries(Position& primary){
    demand(find(primary.object)==&primary&&primary.instanceClass==AiObjectClass::PrimaryReal,"Secondary registration requires the actual primary owner");
    visit(primary,primary.object.sibling,0);
    visit(primary,primary.object.child(graph_.context),0);
}
bool AiRealPositions::sharedHierarchyHasNoSecondary(Position& primary,const std::function<bool(ObjectNode&)>& constructed)const{
    demand(find(primary.object)==&primary&&primary.instanceClass==AiObjectClass::PrimaryShared&&constructed,
        "Expected an attached Shared primary and its live construction order");
    std::function<bool(ObjectNode*,size_t)> empty=[&](ObjectNode* node,size_t depth){
        if(!node||!constructed(*node))return true;
        demand(depth<=graph_.nodes.size(),"Cycle in Shared primary hierarchy");
        if(const auto* component=find(*node))return component->isPrimary(); // A primary ends this entire invocation.
        return empty(node->sibling,depth+1)&&empty(node->child(graph_.context),depth+1);
    };
    return empty(primary.object.sibling,0)&&empty(primary.object.child(graph_.context),0);
}
void AiRealPositions::change(Position& position,int side,const SideOwner& source,unsigned depth)const{
    demand(depth<4096,"Native guard: AI position side propagation exceeds admitted depth");
    if(!source){
        std::string missing="Vehicle AI requires initialized Real side and Information for "+position.definition.name;
        for(const auto& plugin:position.definition.plugins)if(plugin)missing+=" "+plugin->name;
        throw std::runtime_error(missing);
    }
    auto real=source(position);
    if(real.current==side)return;
    demand(bool(real.setRealSide),"Missing original AIObjectReal::setSide");
    real.setRealSide(side);
    demand(real.current==side,"AIObjectReal::setSide did not publish the requested side");
    if(position.isPrimary()){
        for(size_t i=0;i<position.secondaries.size();++i)change(*position.secondaries[i],real.current,source,depth+1);
    }else{
        demand(position.primary,"Native guard: secondary side change has no registered primary");
        change(*position.primary,side,source,depth+1);
    }
}
void AiRealPositions::setSide(Position& position,int side,const SideOwner& source)const{
    demand(find(position.object)==&position,"AI side assignment received a different position owner");
    demand(side>=0&&side<=256,"Native guard: Real side exceeds Information slots");
    change(position,side,source,0);
}
}
