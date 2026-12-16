// SPDX-License-Identifier: GPL-3.0-or-later
#include "jeep_live.hpp"
#include "emitted_object_world.hpp"
#include "ai_server_spawn_selection.hpp"
#include "vehicle_control_messages.hpp"
#pragma STDC FP_CONTRACT OFF
namespace bf {
namespace {
std::vector<SoldierPlayerOwner*> guidedOwners(const SoldierPlayerOwners& local,AiServerPlacedSpawnWorld* hosted){
    std::vector<SoldierPlayerOwner*> result;
    for(const auto& owner:local.records())result.push_back(owner.get());
    if(hosted)hosted->visitDynamics([&](VehicleDynamics& body){
        for(const auto& [id,node]:body.controlObjectIds){
            (void)id;auto* owner=hosted->occupyingPlayer(body.graph.nodes.at(node)->object);
            if(owner&&std::find(result.begin(),result.end(),owner)==result.end())result.push_back(owner);
        }
    });
    return result;
}
}
void JeepLiveWorld::bindVehicleIdentities(ObjectIdentityRegistry* ids){
    demand(!objectIdentities,"Vehicle identities already bound");
    if(!ids){ownedObjectIdentities=std::make_unique<ObjectIdentityRegistry>();ids=ownedObjectIdentities.get();}
    objectIdentities=ids;
    if(auto owner=emittedObjects.lock())owner->bindIdentities(ids);
    for(size_t i=0;i<bodies.size();++i)registerVehicleIdentities(i);
}
void JeepLiveWorld::registerVehicleIdentities(size_t model){
    if(!objectIdentities)return;
    for(auto& node:bodies.at(model)->graph.nodes){
        auto* object=&node->object;
        demand(!vehicleIdentities.count(object),"Vehicle object registered twice");
        auto& entry=vehicleIdentities[object];entry.object=object;
        objectIdentities->constructIdentity(entry);
        if(object->templateClass==0xc4c9){
            auto& graph=bodies.at(model)->graph;const auto index=graph.index(*object);
            auto& sonar=vehicleSonars[entry.id];
            sonar.model=model;sonar.node=index;sonar.definition=VehicleSonar::load(graph.model.nodes[index]);
            sonar.state.definition=&sonar.definition;
            const auto id=entry.id;
            object->flagCalls.addUpdate=[this,id](ObjectNode&){activeVehicleSonars.insert(id);};
            object->flagCalls.removeUpdate=[this,id](ObjectNode&){activeVehicleSonars.erase(id);};
            if(object->flags&0x1000)activeVehicleSonars.insert(id);
        }
    }
}
void JeepLiveWorld::registerLocalSoldierIdentity(SoldierPreview& soldier){
    if(!objectIdentities)return;
    auto* object=&soldier.state().object;
    if(vehicleIdentities.count(object))return;
    if(objectIdentities->registeredId(*object))return; // Canonical actor already owns this ID.
    auto& entry=vehicleIdentities[object];entry.object=object;objectIdentities->constructIdentity(entry);
}
void JeepLiveWorld::unregisterOwnedObjectIdentity(ObjectNode& object){
    if(auto entry=vehicleIdentities.find(&object);entry!=vehicleIdentities.end()){
        if(object.templateClass==0xc4c9){
            vehicleSonars.erase(entry->second.id);
            activeVehicleSonars.erase(entry->second.id);
            object.flagCalls.addUpdate={};object.flagCalls.removeUpdate={};
        }
        objectIdentities->unregisterObject(entry->second);vehicleIdentities.erase(entry);
    }
}
void JeepLiveWorld::unregisterVehicleIdentities(size_t model){
    if(!objectIdentities)return;
    for(auto& node:bodies.at(model)->graph.nodes)unregisterOwnedObjectIdentity(node->object);
}
std::optional<size_t> JeepLiveWorld::modelForObject(const ObjectNode& object)const{
    for(size_t i=0;i<bodies.size();++i)if(bodies[i]->graph.findIndex(object))return i;
    return {};
}
bool JeepLiveWorld::reservedVehicleStation(const VehicleCollisionGraph& graph,size_t owner)const{
    auto model=modelForObject(graph.nodes.at(owner)->object);
    return model&&reservedVehicleStations.count({*model,owner});
}
void JeepLiveWorld::dispatchLocalVehicleControl(size_t model,size_t owner,int message){
    auto& body=*bodies.at(model);auto& graph=body.graph;
    std::function<void(ObjectNode&)> dispatch=[&](ObjectNode& object){
        auto index=graph.findIndex(object);if(!index)return; // Soldier attachment has its own actual owner.
        const auto& node=graph.model.nodes.at(*index);const auto& type=node.type;
        if(type=="playercontrolobject"&&*index!=owner)return;
        if(type=="camera"){
            if(message==2||message==3){
                auto reset=[&](auto& list){for(auto& value:list)if(value->modelIndex==model)
                    for(auto& p:value->positions)if(p.definition.owner==owner)p.camera.resetView();};
                reset(jeeps);reset(planes);reset(mounts);
            }
        }else if(type=="simpleobject"||type=="entrypoint"||type=="spawnpoint")return;
        else if(type=="firearms"&&!mountedWeaponForwardsControlMessage(graph,*index))return;
        else if(handleVehicleEquipmentControlMessage(graph,&body,*index,message,dispatch))return;
        for(auto* child=object.child(graph.context);child;child=child->sibling)dispatch(*child);
    };
    dispatch(graph.nodes.at(owner)->object);
}
void JeepLiveWorld::enterLocalVehicle(size_t model,size_t owner,bool fake){
    demand(currentSoldier&&!driving(),"Local PCO enter requires its previous controlled soldier");
    auto& body=*bodies.at(model);auto& graph=body.graph;
    if(!fake)demand(!reservedVehicleStation(graph,owner)&&(!hostedPlacements||!hostedPlacements->seatOccupied(graph,owner)),"PCO already occupied");
    bool found=false;
    auto select=[&](auto& list,std::optional<size_t>& selected,size_t& position){
        for(size_t i=0;i<list.size();++i)if(list[i]->modelIndex==model){
            for(size_t j=0;j<list[i]->positions.size();++j)if(list[i]->positions[j].definition.owner==owner){
                selected=i;position=j;found=true;return;
            }
        }
    };
    select(jeeps,driver,jeepPosition);if(!found)select(planes,pilot,planePosition);if(!found)select(mounts,mounted,mountPosition);
    demand(found,"Created PCO lacks its shared occupied provider/camera");
    const auto& node=graph.model.nodes.at(owner);
    const auto forward=node.properties.find("setforwardmod");
    const auto plain=node.properties.find("forwardmod");
    const float speed=forward!=node.properties.end()?node.scalar("setforwardmod"):plain!=node.properties.end()?node.scalar("forwardmod"):0;
    if(speed>0){demand(owner==0,"ForwardMod requires selected root physics");body.body.linear.velocity=graph.nodes.front()->object.worldTransform().columns[2].xyz*speed;}
    auto& position=occupiedPosition();position.camera.resetView();
    currentSoldier->attachVehicleSeat(graph.nodes[position.definition.seat]->object,position.definition.seatless);
    applySoldierSeatAnimation(*currentSoldier,graph,position.definition);
    dispatchLocalVehicleControl(model,owner,2);dispatchLocalVehicleControl(model,owner,4);
    reservedVehicleStations.erase({model,owner});
    graph.setStationOccupied(owner,true);
    if(hostedPlacements)hostedPlacements->setLocalSeat(graph,owner,true,fake);
    else graph.assignControlledPhysics(owner);
    if(graph.nodes[owner]->mobile&&body.body.sleepiness<=0)body.body.sleepiness=body.parameters.framesBeforeSleep;
}
void JeepLiveWorld::destroyOnVehicleExit(size_t model,size_t node){
    // PCO::exit calls GameServer::giveDamage0x3f127c, whose first state gate
    // permits only playing1. firstEndGame/endGame clear control without damage.
    if(conquest&&!conquest->playing())return;
    auto& body=*bodies.at(model);const auto& source=body.graph.model.nodes.at(node);
    const bool enabled=(source.properties.count("destroyonexit")&&source.scalar("destroyonexit")!=0)||
        (source.properties.count("setdestroyonexit")&&source.scalar("setdestroyonexit")!=0);
    if(enabled)damageVehicle(body,node,10000000000.f,V3{0,0,0},{});
}
void JeepLiveWorld::exitGuidedControl(SoldierPlayerOwner& owner,bool fake){
    if(owner.bot){demand(bool(hostedGuidedExit),"Guided PCO exit requires canonical hosted services");hostedGuidedExit(owner,fake);return;}
    demand(&owner==&localPlayerOwner()&&currentSoldier&&driving(),"Guided exit lost its local PCO");
    const size_t model=*drivenModel(),node=*occupiedControlNode();auto& body=*bodies.at(model);
    const auto exit=occupiedExit();
    const auto pose=originalMatrixMultiply(placementTransform(exit.position,exit.rotation),body.graph.nodes[node]->object.worldTransform());
    dispatchLocalVehicleControl(model,node,5);dispatchLocalVehicleControl(model,node,3);
    currentSoldier->leaveVehicleSeat(pose,body.body.linear.velocity);
    body.resetSubmarineFloaters(node);body.graph.setStationOccupied(node,false);
    if(hostedPlacements)hostedPlacements->setLocalSeat(body.graph,node,false,fake);
    else body.graph.assignControlledPhysics(node,false);
    if(fake)reservedVehicleStations[{model,node}]=owner.player.id;
    else reservedVehicleStations.erase({model,node});
    occupiedCamera().resetView();driver.reset();pilot.reset();mounted.reset();
    destroyOnVehicleExit(model,node);
    if(!fake)returnGuidedControl(owner);
}
bool JeepLiveWorld::returnGuidedControl(SoldierPlayerOwner& owner){
    if(owner.player.returnVehicleId==UINT32_MAX)return false;
    demand(objectIdentities,"Guided return requires the shared ObjectManager");
    auto* object=objectIdentities->registeredObject(owner.player.returnVehicleId);
    if(object)if(auto model=modelForObject(*object)){
        const auto node=bodies[*model]->graph.findIndex(*object);
        if(node&&bodies[*model]->graph.model.nodes[*node].type=="playercontrolobject"){
            if(owner.bot){demand(bool(hostedGuidedEnter),"Guided return requires hosted PCO entry");hostedGuidedEnter(owner,bodies[*model]->graph,true);}
            else enterLocalVehicle(*model,*node,true);
        }
    }
    // GameServer0x3f56c4 clears after the attempted entry, even if lookup fails.
    owner.player.returnVehicleId=UINT32_MAX;
    if(!owner.player.alive){
        if(owner.bot){if(owner.soldier()&&owner.soldier()->seated())hostedGuidedExit(owner,false);}
        else if(driving()){
            // Recursive dead exit releases control; the ordinary death owner
            // subsequently handles the retained associated soldier/death camera.
            occupiedDynamics().graph.assignControlledPhysics(*occupiedControlNode(),false);
            if(occupiedPosition().definition.seatless&&(currentSoldier->state().object.flags&1))destroySoldierObject(*currentSoldier);
            else clearOccupiedSeat();
        }
    }
    return true;
}
bool JeepLiveWorld::launchGuidedVehicle(size_t firingModel,size_t firingNode,SoldierPlayerOwner& owner,
        const VehicleModel& target,const VehicleWeaponShot& shot,double worldTime){
    auto* controlled=owner.bot?owner.controlledObject():playerControlledObject(owner.player.id);
    auto& firingRoot=bodies.at(firingModel)->graph.nodes.at(firingNode)->object.root();
    if(!controlled||&controlled->root()!=&firingRoot)return false;
    demand(objectIdentities&&vehicleIdentities.count(&firingRoot),"Guided launch requires the firing root's real ObjectManager ID");
    if(owner.bot)demand(hostedGuidedEnter&&hostedGuidedExit,"Guided launch requires hosted PCO transitions");
    auto model=std::make_unique<VehicleModel>(target);model->spawnPlacement.reset();model->spawner.clear();model->team=0;
    // createObjectOnAllClients receives position and fire DOF as Euler input;
    // fireBarrel assigns its complete prepared matrix after factory registration.
    model->world=placementTransform(shot.world.columns[3].xyz,shot.world.columns[2].xyz);
    auto& definition=*model;createdVehicleModels.push_back(std::move(model));
    const size_t created=addVehicle(definition);guidedVehicleModels.insert(created);
    registerVehicleWeapons(created);registerVehicleSupplies(created);
    if(hostedVehicleCreated)hostedVehicleCreated(created);
    auto& body=*bodies.at(created);body.graph.nodes.front()->object.setRootAbsoluteTransformation(shot.world);
    body.body.linear.position=shot.world.columns[3].xyz;
    if(vehicleSpawned)vehicleSpawned(created);
    const uint32_t returnId=vehicleIdentities.at(&firingRoot).id;
    exitGuidedControl(owner,true);
    if(owner.bot)hostedGuidedEnter(owner,body.graph,true);else enterLocalVehicle(created,0,true);
    owner.player.lastVehicleToggle=float(worldTime);
    if(!owner.bot)lastUse=owner.player.lastVehicleToggle;
    owner.player.returnVehicleId=returnId;
    return true;
}
void JeepLiveWorld::killGuidedPlayer(SoldierPlayerOwner& owner){
    if(!owner.player.alive)return;
    auto* soldier=owner.soldier();demand(soldier,"Guided kill lost its associated soldier");
    // killPlayer clears alive, transfers control and creates the death camera
    // before giving the default soldier its lethal Armor damage.
    if(owner.bot){demand(bool(hostedGuidedKill),"Guided kill requires hosted player lifecycle");hostedGuidedKill(owner);}
    else killed(*soldier);
    if(!soldier->dead())soldier->damage(soldier->obstacleArmor()->hitpoints);
}
void JeepLiveWorld::prepareGuidedDamage(size_t model,size_t node,float amount){
    auto& body=*bodies.at(model);auto& graph=body.graph;
    auto* armor=body.armorFor(node);
    if(!armor||armor->hitpoints-amount>.001f||!objectIdentities)return;
    const auto hitPco=graph.modelIndex.controlOwner(node);if(!hitPco)return;
    auto& dying=graph.nodes.at(*hitPco)->object;
    auto identity=vehicleIdentities.find(&dying);if(identity==vehicleIdentities.end())return;
    const auto pose=dying.worldTransform();const auto& source=graph.model.nodes.at(*hitPco);
    auto scalar=[&](const char* set,const char* plain){return source.properties.count(set)?source.scalar(set):source.properties.count(plain)?source.scalar(plain):0.f;};
    const float delay=scalar("setcameradelaytime","cameradelaytime"),distance=scalar("setcameradelaydistance","cameradelaydistance");
    for(auto* record:guidedOwners(playerOwners_,hostedPlacements)){
        auto& owner=*record;const auto returnId=owner.player.returnVehicleId;
        if(!owner.player.alive||returnId==UINT32_MAX)continue;
        auto* controlled=owner.bot?owner.controlledObject():playerControlledObject(owner.player.id);
        // The launcher remains registered as occupied after fake exit.
        if(returnId!=identity->second.id&&controlled!=&dying)continue;
        exitGuidedControl(owner,false);
        controlled=owner.bot?owner.controlledObject():playerControlledObject(owner.player.id);
        auto* returned=objectIdentities->registeredObject(returnId);
        if(delay>0&&controlled&&controlled==returned){
            auto cameraPose=pose;
            cameraPose.columns[3].xyz=pose.columns[3].xyz-pose.columns[2].xyz*distance;
            if(owner.bot){demand(hostedPlacements,"Guided camera lost its hosted station");hostedPlacements->occupiedStation(owner).camera.setTemporaryTransformation(cameraPose,delay);}
            else occupiedCamera().setTemporaryTransformation(cameraPose,delay);
        }
        // A lethal hit on the reserved launcher returns first, then kills the
        // player who is again occupying that same dying PCO.
        if(controlled==&dying)killGuidedPlayer(owner);
    }
}
void JeepLiveWorld::guidedVehicleDestroyed(size_t model,size_t node){
    if(!objectIdentities)return;
    auto& graph=bodies.at(model)->graph;auto identity=vehicleIdentities.find(&graph.nodes.at(node)->object);
    if(identity==vehicleIdentities.end())return;
    for(auto* record:guidedOwners(playerOwners_,hostedPlacements)){
        auto& owner=*record;if(owner.player.returnVehicleId==UINT32_MAX)continue;
        auto* controlled=owner.bot?owner.controlledObject():playerControlledObject(owner.player.id);
        if(owner.player.returnVehicleId==identity->second.id){
            // PCO message21 on the reserved launcher calls GameServer::killPlayer.
            killGuidedPlayer(owner);
        }else if(controlled){
            auto selected=graph.findIndex(*controlled);
            if(selected&&graph.modelIndex.contains(node,*selected))exitGuidedControl(owner,false);
        }
    }
}
}
