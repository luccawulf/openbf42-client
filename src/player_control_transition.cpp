// SPDX-License-Identifier: GPL-3.0-or-later
#include "player_control_transition.hpp"
#include "player_construction.hpp"
namespace bf {
namespace {
ObjectNode* query(ObjectNode& object,const PlayerControlServices& services){
    demand(bool(services.queryObject),"Player transition requires the actual IObject query");
    return services.queryObject(object);
}
void message(PlayerConstruction& player,int id,const PlayerControlServices& services){
    auto* object=player.controlState().controlled;
    demand(object&&bool(services.handleMessage),"Player transition requires the actual current object's message handler");
    services.handleMessage(*object,id,player);
}
}
PlayerControlBinding* PlayerControlTransitions::control(ObjectNode* object,const PlayerControlServices& services){
    if(object)object=query(*object,services);
    unsigned depth=0;
    while(object){
        demand(++depth<=4096,"Native guard: player control parent cycle");
        demand(bool(services.queryControl),"Player transition requires the actual PCO query");
        if(auto* pco=services.queryControl(*object))return pco;
        object=object->parent;
        if(object)object=query(*object,services);
    }
    return nullptr;
}
void PlayerControlTransitions::setDefaultCamera(PlayerConstruction& player,ObjectNode* object,const PlayerControlServices& services){
    if(auto* pco=control(object,services)){
        demand(bool(pco->enter),"Default camera requires the real PCO enter method");
        pco->enter(&player,false);
    }
    player.controlState().defaultCamera=object; // After enter, even if it changed control.
}
void PlayerControlTransitions::setDefaultVehicle(PlayerConstruction& player,ObjectNode* object){
    // Original direct field store54ab60; canonical object construction and
    // interface admission belong to the actual caller, not native bot mode.
    player.identity().defaultVehicle_=object;
}
bool PlayerControlTransitions::setVehicleInner(PlayerConstruction& player,ObjectNode* object,int input,const PlayerControlServices& services){
    auto& state=player.controlState();
    auto clear=[&]{state.controlled=nullptr;state.selectedCamera=nullptr;return true;};
    if(!object)return clear();
    auto* pco=control(object,services);if(!pco)return clear();
    demand(bool(pco->cameras),"Player transition requires the actual PCO camera list");
    if(pco->cameras().empty())return clear();
    if(state.controlled){message(player,5,services);message(player,3,services);}
    player.identity().inputId_=input;
    state.controlled=query(*object,services);
    message(player,2,services);message(player,4,services);
    // Original rereads the live list after both messages, not its earlier head.
    const auto& cameras=pco->cameras();
    demand(!cameras.empty(),"Native guard: original selected-camera list became empty during messages");
    state.selectedCamera=cameras.front();
    if(state.controlled)state.controlled->root().firstVehicleEntry();
    return true;
}
void PlayerControlTransitions::clearObjects(PlayerConstruction& player,const PlayerControlServices& services){
    auto& objects=player.controlState().networkObjects;
    for(auto* object:objects){
        demand(object&&bool(services.networkObject),"Player object-list cleanup requires the actual network component query");
        const auto network=services.networkObject(*object);
        demand(network.has_value(),"Native guard: retained controlled object lost its original raw network component");
        if(network->ownerPlayerId)*network->ownerPlayerId=-1;
    }
    objects.clear();
}
void PlayerControlTransitions::buildObjects(PlayerConstruction& player,ObjectNode& object,int input,const PlayerControlServices& services,unsigned depth){
    demand(depth<4096,"Native guard: player controlled-object hierarchy cycle");
    demand(bool(services.networkObject),"Player object-list construction requires actual raw network component/query state");
    if(const auto network=services.networkObject(object)){
        if(network->ownerPlayerId)*network->ownerPlayerId=player.identity().id();
        player.controlState().networkObjects.push_back(&object);
    }
    demand(bool(services.child),"Player object-list construction requires actual child selection");
    auto* child=services.child(object);if(child)child=query(*child,services);
    unsigned siblings=0;
    while(child){
        demand(++siblings<=4096,"Native guard: player controlled-object sibling cycle");
        demand(bool(services.templateClass),"Player object-list traversal requires actual template class");
        const auto kind=services.templateClass(*child);
        bool recurse=kind==0x9493; // CID_BFSoldierTemplate,8f02b4.
        if(!recurse){
            demand(bool(services.queryControl),"Player child traversal requires actual direct PCO query");
            if(!services.queryControl(*child))recurse=services.templateClass(*child)==0x949a; // Flag.
        }
        if(recurse)buildObjects(player,*child,input,services,depth+1);
        child=child->sibling;if(child)child=query(*child,services);
    }
}
bool PlayerControlTransitions::setVehicle(PlayerConstruction& player,ObjectNode* object,int input,const PlayerControlServices& services){
    auto& state=player.controlState();
    if(object==state.controlled&&input==player.identity().inputId_)return true;
    if(!object&&!state.controlled)return true;
    if(!setVehicleInner(player,object,input,services))return false;
    player.identity().inputId_=input;
    clearObjects(player,services);
    if(state.controlled){
        auto* actual=query(*state.controlled,services);
        demand(actual,"Native guard: controlled player's original IObject query returned null");
        buildObjects(player,*actual,player.identity().inputId_,services,0);
    }
    return true;
}
}
