// SPDX-License-Identifier: GPL-3.0-or-later
#include "jeep_live.hpp"
#include "precise_pose.hpp"
#include "camera_vehicle_fov.hpp"
#include "emitted_object_world.hpp"
#include "particle_effects.hpp"
#include "ai_server_spawn_selection.hpp"
#include "conquest_object.hpp"
#include "scene_animation.hpp"
#include "vehicle_entry.hpp"
#include "explosion_queries.hpp"
#include "player_score.hpp"
namespace bf {

JeepLiveWorld::Jeep::Jeep(size_t i,const VehicleModels& models,const Terrain& t,const ContactMaterials& m):
    Jeep(i,models.vehicles[i],models.meshes,t,m) {}
JeepLiveWorld::Jeep::Jeep(size_t i,const VehicleModel& model,const std::map<std::string,Mesh>& meshes,const Terrain& t,const ContactMaterials& m):
    modelIndex(i),physics(model,meshes,t,m) {
    for(auto position:vehiclePositions(physics.graph))positions.emplace_back(position,model,physics);
}
JeepLiveWorld::Plane::Plane(size_t i,const VehicleModels& models,PassiveVehiclePhysics& body):
    Plane(i,models.vehicles[i],body) {}
JeepLiveWorld::Plane::Plane(size_t i,const VehicleModel& model,PassiveVehiclePhysics& body):modelIndex(i),physics(body) {
    for(auto position:vehiclePositions(physics.graph))positions.emplace_back(position,model,physics);
}
JeepLiveWorld::Mount::Mount(size_t i,const VehicleModels& models,PassiveVehiclePhysics& body):Mount(i,models.vehicles[i],body) {}
JeepLiveWorld::Mount::Mount(size_t i,const VehicleModel& model,PassiveVehiclePhysics& body):modelIndex(i),physics(body) {
    for(auto position:vehiclePositions(physics.graph))positions.emplace_back(position,model,physics);
}
const SoldierPlayerOwner* JeepLiveWorld::mapVehicleOccupant(size_t model) const {
    if(!hostedPlacements)return drivenModel()==model?&localPlayerOwner():nullptr;
    return hostedPlacements->mapVehicleOccupant(dynamics(model));
}
VehicleDynamics& JeepLiveWorld::occupiedDynamics() const {demand(driving(),"No occupied vehicle");if(mounted)return mounts[*mounted]->physics;return driver?static_cast<VehicleDynamics&>(jeeps[*driver]->physics):planes[*pilot]->physics;}
JeepLiveWorld::Jeep::Position& JeepLiveWorld::occupiedPosition() const {
    demand(driving(),"No occupied vehicle position");
    if(mounted)return mounts[*mounted]->positions.at(mountPosition);
    return driver?jeeps[*driver]->positions.at(jeepPosition):planes[*pilot]->positions.at(planePosition);
}
const VehicleExit& JeepLiveWorld::occupiedExit() const {return occupiedPosition().exit;}
VehicleSeatCamera& JeepLiveWorld::occupiedCamera() const {return occupiedPosition().camera;}
void JeepLiveWorld::updateVehicleCameraFov(float& current){
    if(driving()){
        auto& camera=occupiedCamera();
        originalCameraVehicleFov(camera.enclosingPcoFov,current,camera.savedVehicleFov,vehicleFovSet);
    }else if(vehicleFovSet&&currentSoldier&&!currentSoldier->dead()){
        // The on-foot BFSoldier is itself a PCO with a zero vehicle FOV.
        float soldierCameraSaved=1;
        originalCameraVehicleFov(0.f,current,soldierCameraSaved,vehicleFovSet);
    }
}
std::optional<size_t> JeepLiveWorld::occupiedControlNode() const {return driving()?std::optional<size_t>{occupiedPosition().definition.owner}:std::nullopt;}
bool JeepLiveWorld::personalWeaponSeat() const {
    const auto station=occupiedControlNode();
    if(!station)return false;
    const auto& nodes=occupiedDynamics().graph.model.nodes;
    const auto& seat=occupiedPosition().definition;
    return nodes[*station].usesSoldierWeapons||(!seat.seatless&&(nodes.at(seat.seat).seatFlags&0x40));
}
std::optional<VehicleControlMap> JeepLiveWorld::occupiedControlMap() const {
    if(!driving()||personalWeaponSeat())return {};
    return vehicleControlMap(occupiedDynamics().graph.model.nodes[*occupiedControlNode()]);
}
std::optional<bool> JeepLiveWorld::environmentSoundEnabled() const {
    if(!currentSoldier)return {};
    if(deathCamera.active||!driving())return true;
    const auto& seat=occupiedPosition().definition;return !seat.seatless&&(occupiedDynamics().graph.model.nodes.at(seat.seat).seatFlags&8)!=0;
}
std::optional<int> JeepLiveWorld::seatNumber() const {return driving()?std::optional<int>{occupiedPosition().definition.id+1}:std::nullopt;}
void JeepLiveWorld::selectSeat(SoldierPreview& soldier,int number) {
    if(!driving()||soldier.dead()||number<1||number>9||seatNumber()==number)return;
    if(!occupiedPosition().definition.permits(number-1))return;
    auto& positions=mounted?mounts[*mounted]->positions:driver?jeeps[*driver]->positions:planes[*pilot]->positions;
    auto selected=std::find_if(positions.begin(),positions.end(),[&](const auto& p){return p.definition.id==number-1;});
    auto& physics=occupiedDynamics();
    if(selected==positions.end()||physics.removed()||physics.destroyed(selected->definition.owner)||reservedVehicleStation(physics.graph,selected->definition.owner)||
        (hostedPlacements&&hostedPlacements->seatOccupied(physics.graph,selected->definition.owner)))return;
    // GameServer::checkPlayerTriggers switches directly: no entry radius,
    // vehicle speed or restricted-exit obstruction gate. Both seat cameras
    // retain their independent angular state through old-owner exit/new enter.
    size_t next=size_t(selected-positions.begin());auto oldDriver=driver,oldPilot=pilot,oldMounted=mounted;
    lastUse=0;forcedExit(soldier,true);
    driver=oldDriver;pilot=oldPilot;mounted=oldMounted;
    if(mounted)mountPosition=next;else if(driver)jeepPosition=next;else planePosition=next;
    selected->camera.resetView();
    soldier.attachVehicleSeat(physics.graph.nodes[selected->definition.seat]->object,selected->definition.seatless);
    applySoldierSeatAnimation(soldier,physics.graph,selected->definition);
    physics.graph.setStationOccupied(selected->definition.owner,true);
    if(hostedPlacements)hostedPlacements->setLocalSeat(physics.graph,selected->definition.owner,true);
    message.clear();
}
void JeepLiveWorld::forcedExit(SoldierPreview& soldier,bool remember) {
    auto& body=occupiedDynamics();const auto& exit=occupiedExit();
    auto world=originalMatrixMultiply(placementTransform(exit.position,exit.rotation),body.graph.nodes[*occupiedControlNode()]->object.worldTransform());
    if(auto pose=body.eagleExitPose(*occupiedControlNode()))world=*pose;
    soldier.leaveVehicleSeat(world,body.body.linear.velocity);if(remember)soldier.rememberVehicleExit(body.graph.nodes.front()->object);
    clearOccupiedSeat();
}
float JeepLiveWorld::pilotClearance(PassiveVehiclePhysics& body){
    const auto p=body.graph.nodes.front()->object.worldPosition();
    return p.y-std::max(terrain.facetedCollisionSurfaceAt(p.x,p.z).height,terrain.waterLevelAt(p));
}
bool JeepLiveWorld::pilotAirborne(PassiveVehiclePhysics& body,float clearance){
    auto& root=body.graph.nodes.front()->object;
    // Sample the undercarriage too. Carrier decks are vehicle collision surfaces.
    auto aboveSurface=[&](V3 point,float margin){
        if(point.y-std::max(terrain.facetedCollisionSurfaceAt(point.x,point.z).height,terrain.waterLevelAt(point))<=margin)return false;
        const V3 start=point+V3{0,.25f,0},end=point-V3{0,margin,0};
        return !scenery.intersectsLine(start,end)&&!collisions.intersectsLine(start,end,root);
    };
    if(clearance<=1||!aboveSurface(root.worldPosition(),2.5f))return false;
    for(const auto& wheel:body.springs)
        if(!aboveSurface(body.graph.nodes[wheel.first]->object.worldPosition(),1.25f))return false;
    return true;
}
bool JeepLiveWorld::pilotLowAltitudeWarning(){
    if(!pilot||occupiedControlNode()!=0||!player.alive||isGuidedVehicle(planes[*pilot]->modelIndex))return lowAltitude=false;
    auto& body=planes[*pilot]->physics;
    const float threshold=body.pilotSystems.warningHeight;
    if(threshold<=0||body.destroyed())return lowAltitude=false;
    const auto clearance=pilotClearance(body);
    return lowAltitude=clearance<(lowAltitude?threshold+5:threshold)&&pilotAirborne(body,clearance);
}
void JeepLiveWorld::handleVehicleUse(SoldierPreview& soldier,const JeepLiveInput& in,double time){
    const bool press=in.usePressed||(in.use&&!previousUse);
    previousUse=in.use;
    if(in.cancelPilotUse&&pilot&&planes[*pilot]->physics.pilotSystems.ejectionSeat){
        exitGestureModel.reset();waitUseRelease=in.use;return;
    }
    if(waitUseRelease){waitUseRelease=in.use;return;}
    auto index=drivenModel();
    if(exitGestureModel&&index!=exitGestureModel){exitGestureModel.reset();return;}
    if(!in.use&&!press&&!exitGestureModel)return;
    auto normalExit=[&]{
        if(time-double(lastUse)>=1&&toggle(soldier))lastUse=float(time);
    };
    if(pilot&&occupiedControlNode()==0&&player.alive&&!soldier.dead()){
        auto& body=planes[*pilot]->physics;
        if(body.pilotSystems.ejectionSeat&&pilotAirborne(body,pilotClearance(body))){
            if(!exitGestureModel){
                if(!press||time-double(lastUse)<1)return;
                exitGestureModel=index;exitGestureStart=ticks;
            }
            if(ticks-exitGestureStart>=18){
                normalExit();exitGestureModel.reset();waitUseRelease=in.use;
            }else if(!in.use){
                auto& root=body.graph.nodes.front()->object;
                auto position=root.worldPosition();
                float top=position.y;
                if(auto bounds=body.graph.physicsBounds(0)){
                    const auto pose=root.worldTransform();
                    for(int mask=0;mask<8;++mask){
                        const V3 p{mask&1?bounds->maximum.x:bounds->minimum.x,mask&2?bounds->maximum.y:bounds->minimum.y,mask&4?bounds->maximum.z:bounds->minimum.z};
                        top=std::max(top,(pose*simd::float4{p.x,p.y,p.z,1}).y);
                    }
                }
                position.y=top+2.5f;
                const auto seatPose=soldier.state().object.worldTransform();
                auto exitPose=placementTransform(position,{});
                auto forward=body.graph.nodes[*occupiedControlNode()]->object.worldTransform().columns[2].xyz;forward.y=0;
                if(simd_length_squared(forward)>.0001f){
                    forward=simd_normalize(forward);
                    exitPose.columns[0].xyz=V3{forward.z,0,-forward.x};exitPose.columns[2].xyz=forward;
                }
                soldier.leaveVehicleSeat(exitPose,{});
                soldier.rememberVehicleExit(root);clearOccupiedSeat();
                if(modPresentation.launchAcceleration>0){
                    soldier.beginSeatLaunch(modPresentation.launchAcceleration,modPresentation.burnSeconds,modPresentation.openBy);
                    if(weaponEvent){
                        VehicleWeaponEvent event;event.kind=VehicleWeaponEvent::Kind::EndEffect;
                        event.effect=modPresentation.launchEffect;event.world=seatPose;
                        weaponEvent(event);
                    }
                }else soldier.enterParatrooperSpawn();
                if(auto* armor=soldier.obstacleArmor())damageSoldier(soldier,armor->maxHitpoints*(2.f/3.f),position,{});
                lastUse=float(time);message.clear();
            }
            return;
        }
    }
    if(exitGestureModel){exitGestureModel.reset();waitUseRelease=in.use;return;}
    if(in.use)normalExit();
}
void JeepLiveWorld::togglePilotLandingGear(){
    if(!pilot||occupiedControlNode()!=0||!playerState().alive)return;
    auto& plane=*planes[*pilot];
    if(isGuidedVehicle(plane.modelIndex)||plane.physics.destroyed())return;
    const auto retract=plane.physics.toggleManualLandingGear();
    gearNotice=retract?(*retract?"up":"down"):"fixed";
    gearNoticeStart=ticks;
}
void JeepLiveWorld::clearOccupiedSeat(){
    auto& body=occupiedDynamics();const auto owner=*occupiedControlNode();
    if(pilot&&owner==0)planes[*pilot]->physics.releaseManualLandingGear();
    gearNotice=nullptr;lowAltitude=false;exitGestureModel.reset();
    body.resetSubmarineFloaters(owner);body.graph.setStationOccupied(owner,false,currentSoldier&&currentSoldier->seated());
    if(hostedPlacements)hostedPlacements->setLocalSeat(body.graph,owner,false);
    else if(owner==0)localDriverExitTime[&body]=collisionWorldTime();
    occupiedCamera().resetView();driver.reset();pilot.reset();mounted.reset();
}
void JeepLiveWorld::detachSoldierObject(SoldierPreview& soldier) {
    if(!soldier.seated())return;
    if(driving()&&currentSoldier==&soldier){forcedExit(soldier,false);return;}
    // exitPlayer releases the player but deliberately retains the PCO's
    // associated soldier. A later destroyObject must still perform exit(false).
    auto* parent=soldier.state().object.parent;
    for(auto* body:bodies)for(const auto& position:vehiclePositions(body->graph))
        if(&body->graph.nodes[position.seat]->object==parent){
            auto exit=VehicleExit::load(body->graph.model.nodes[position.owner]);
            auto world=originalMatrixMultiply(placementTransform(exit.position,exit.rotation),body->graph.nodes[position.owner]->object.worldTransform());
            if(auto pose=body->eagleExitPose(position.owner))world=*pose;
            const bool occupied=hostedPlacements?hostedPlacements->seatOccupied(body->graph,position.owner):
                (driving()&&&occupiedDynamics()==body&&occupiedControlNode()==position.owner);
            if(!occupied)body->graph.setStationSonar(position.owner,false);
            soldier.leaveVehicleSeat(world,body->body.linear.velocity);return;
        }
    demand(false,"Attached soldier lacks its original PCO exit provider");
}
std::vector<SoldierPreview*> JeepLiveWorld::retainedSoldiers() const {
    std::vector<SoldierPreview*> out;out.reserve(retainedSoldiers_.size());
    for(const auto& soldier:retainedSoldiers_)out.push_back(soldier.get());return out;
}
std::vector<SoldierPreview*> JeepLiveWorld::allSoldiers() const {
    auto out=retainedSoldiers();
    if(hostedSoldiers){auto remote=hostedSoldiers();out.insert(out.end(),remote.begin(),remote.end());}
    if(currentSoldier)out.push_back(currentSoldier);
    for(const auto& owner:playerOwners_.records())if(owner->bot&&independentRootPlayerActive(owner->player.id)&&owner->soldier())out.push_back(owner->soldier());
    return out;
}
SoldierPreview* JeepLiveWorld::findSoldier(uint64_t identity) const {
    for(auto* soldier:allSoldiers())if(reinterpret_cast<uintptr_t>(&soldier->state().object)==identity)return soldier;
    return nullptr;
}
void JeepLiveWorld::retireSoldierObject(uint64_t identity) {
    if(auto* soldier=findSoldier(identity))unregisterOwnedObjectIdentity(soldier->state().object);
    // When the player has not redeployed, the external facade still owns the
    // expired corpse. Its components retire now, independently of its facade.
    if(currentSoldier&&reinterpret_cast<uintptr_t>(&currentSoldier->state().object)==identity){
        collisions.removeSoldier(*currentSoldier);if(localSoldierExpired)localSoldierExpired(*currentSoldier);
        return;
    }
    for(auto i=retainedSoldiers_.begin();i!=retainedSoldiers_.end();++i)
        if(reinterpret_cast<uintptr_t>(&(*i)->state().object)==identity){
            collisions.removeSoldier(**i);if(soldierRemoved)soldierRemoved(**i);
            retainedSoldiers_.erase(i);return;
        }
    for(const auto& owner:playerOwners_.records())if(owner->bot&&owner->soldier()&&reinterpret_cast<uintptr_t>(&owner->soldier()->state().object)==identity){
        collisions.removeSoldier(*owner->soldier());if(soldierRemoved)soldierRemoved(*owner->soldier());
        owner->releaseOwnedSoldier();return;
    }
}
void JeepLiveWorld::destroySoldierObject(SoldierPreview& soldier) {
    if(soldier.state().object.destroyed)return;
    // GameServer::destroyObject 0x3e4fb8 exits the associated PCO synchronously,
    // before BObject disables/queues it. Destruction drains in the normal phase.
    detachSoldierObject(soldier);
    auto complete=soldier.requestObjectDestruction();
    if(complete){const auto identity=reinterpret_cast<uintptr_t>(&soldier.state().object);
        deferObjectRemoval(identity,[this,identity,complete=std::move(complete)]{complete();retireSoldierObject(identity);});}
}
JeepLiveWorld::JeepLiveWorld(const VehicleModels& m,const Terrain& t,const Scene& s,const ContactMaterials& materials,const DamageMaterials* damage,unsigned* sharedBundleVariantOrdinal):vehicleCatalog(m),contactMaterials(materials),terrain(t),player(playerOwners_.add(RespawnPlayer{},false).player),damageMaterials(damage),scenery(s,t.worldSize),collisions(t.worldSize,materials) {
    if(sharedBundleVariantOrdinal)bundleVariantOrdinal=sharedBundleVariantOrdinal;
    deathCameraObject.flags=ObjectNode::rootFlag;
    supplyPlacements=s.supplies;
    scenery.obstacleSound=[this](uint64_t id,M4 pose){if(obstacleSound)obstacleSound(id,pose);};
    for(const auto& model:m.vehicles)try{addVehicle(model);}
    catch(const std::exception& error){throw std::runtime_error("Vehicle "+model.name+": "+error.what());}
    spawnerHolds.bind(bodies);
}
void JeepLiveWorld::bindRootStepExtension(size_t index){
    if(rootStepExtension){
        bodies[index]->beforeRootStep=[this,index](VehicleDynamics& body,float dt){rootStepExtension(index,body,dt);};
    }else bodies[index]->beforeRootStep={};
}
void JeepLiveWorld::setRootStepExtension(std::function<void(size_t,VehicleDynamics&,float)> hook){
    rootStepExtension=std::move(hook);
    for(size_t index=0;index<bodies.size();++index)bindRootStepExtension(index);
}
void JeepLiveWorld::setPropellerFactory(PassiveVehiclePhysics::PropellerFactory factory){
    propellerFactory=std::move(factory);
    for(auto& body:passive)body->setPropellerFactory(propellerFactory);
}
size_t JeepLiveWorld::addVehicle(const VehicleModel& declaration) {
    const VehicleModel* selected=&declaration;
    if(!declaration.leafVariants.empty()||declaration.variantTrees) {
        materializedVehicleModels.push_back(std::make_unique<VehicleModel>(materializeVehicleVariants(declaration,*bundleVariantOrdinal)));
        selected=materializedVehicleModels.back().get();
    }
    const VehicleModel& model=*selected;
    const size_t i=bodies.size();
        if(WillyGroundPhysics::hasCarEngine(model)) {
            jeeps.push_back(std::make_unique<Jeep>(i,model,vehicleCatalog.meshes,terrain,contactMaterials));auto& physics=jeeps.back()->physics;physics.sharedScenery=&scenery;
            bodies.push_back(&physics);
        }else {
            passive.push_back(std::make_unique<PassiveVehiclePhysics>(model,vehicleCatalog.meshes,terrain,contactMaterials));passive.back()->setPropellerFactory(propellerFactory);bodies.push_back(passive.back().get());
            if(auto rig=vehicleCatalog.importedHelicopters.find(model.name);rig!=vehicleCatalog.importedHelicopters.end())
                passive.back()->configureImportedHelicopter(rig->second);
            if(vehicleCatalog.importedAirships.count(model.name))
                passive.back()->configureImportedAirship(ce::campaignRouteAt(vehicleCatalog.importedActorRoutes,model.name,model.world.columns[3].xyz));
            if(auto binding=vehicleCatalog.importedFighterParts.find(model.name);binding!=vehicleCatalog.importedFighterParts.end())
                passive.back()->configureImportedFighter(binding->second,
                    ce::campaignRouteAt(vehicleCatalog.importedActorRoutes,model.name,model.world.columns[3].xyz));
            if(auto binding=vehicleCatalog.importedTruckWheels.find(model.name);binding!=vehicleCatalog.importedTruckWheels.end())
                passive.back()->configureImportedTruck(binding->second,vehicleCatalog.importedWheelSettings.at(model.name),
                    ce::campaignRouteAt(vehicleCatalog.importedActorRoutes,model.name,passive.back()->graph.nodes.front()->object.worldPosition()));
            if(passive.back()->aircraft())planes.push_back(std::make_unique<Plane>(i,model,*passive.back()));
            else if(passive.back()->stationary()||passive.back()->tracked()||passive.back()->ship()||passive.back()->engineLessPlayerObject())mounts.push_back(std::make_unique<Mount>(i,model,*passive.back()));
            auto* p=passive.back().get();
            p->wreckStartsAirborne=[this,p]{return pilotAirborne(*p,pilotClearance(*p));};
            p->criticalDamage=[p](size_t index){p->criticalMessage(index);};
        }
        auto* p=bodies.back();p->sharedScenery=&scenery;p->configureDamage(damageMaterials);
        if(rootStepExtension)bindRootStepExtension(i);
        collisions.add(p->graph,p);p->soldierContacts=[this,p](size_t index,float dt){collisions.gatherVehicle(*p,index,dt);};
        if(auto it=vehicleCatalog.importedHulls.find(canonical(model.name));it!=vehicleCatalog.importedHulls.end()){
            if(!it->second.outlets.empty())eagleDamageEmitters.emplace_back(i,&it->second);
            if(auto* mobile=dynamic_cast<PassiveVehiclePhysics*>(p)){
                mobile->eagleWaterDamageDepth=it->second.waterDamageDepth;
                mobile->eagleHullImpactSound=[this,i](unsigned slot){
                    if(eagleHullSound)eagleHullSound(i,slot,bodies[i]->graph.nodes.front()->object.worldPosition());
                };
            }
        }
        p->destruction=[this,i](size_t index) {
            if(index==0)eagleHullDestroyed(i);
            guidedVehicleDestroyed(i,index);
            const auto remote=hostedSoldiers?hostedSoldiers():std::vector<SoldierPreview*>{};
            for(auto* target:allSoldiers()) {
                if(!target->healthEnabled()||!target->seated())continue;
                auto parent=bodies[i]->graph.findIndex(*target->state().object.parent);
                if(!parent||!bodies[i]->graph.modelIndex.contains(index,*parent))continue;
                // Host PCO message21 exits/destroys its associated soldier,
                // including one whose player has already spawned elsewhere.
                // The hosted death handler releases its AI station and PCO
                // ownership while the associated soldier is still attached.
                if(std::find(remote.begin(),remote.end(),target)==remote.end())detachSoldierObject(*target);
                target->damage(target->obstacleArmor()->hitpoints+100000.f);
                destroySoldierObject(*target);
            }
        };
        for(auto& entry:p->armor) {
            const size_t index=entry.first;
            entry.second.beforeDamage=[this,i,index](float amount){prepareGuidedDamage(i,index,amount);};
            entry.second.explosion=[this,p,index]{explode(*p,index);};
            entry.second.giveCollisionDamage=[this,p](const CollisionDamage& impact){
                damageVehicle(*p,impact.hitNode,impact.amount,impact.place,collisionAttacker(impact,vehicleRootTeam(*p)),true);
                return true;
            };
            entry.second.giveEnvironmentalDamage=[this,p,index](float amount,V3 place){
                damageVehicle(*p,index,amount,place,{-1,false,true,{}});
            };
        }
    if(lifecycle)spawns.registerVehicle(i,model,true);
    if(std::any_of(model.nodes.begin(),model.nodes.end(),[](const auto& n){return n.type=="spawnpoint";}))
        p->armorExpired=[this,i](size_t ancestor){queueVehicleSpawnPointRemoval(i,ancestor);};
    registerVehicleIdentities(i);
    return i;
}
void JeepLiveWorld::configureSupplies(const AnimationRandom& random) {
    demand(!suppliesConfigured&&bool(random),"Invalid/repeated SupplyDepot initialization");
    supplyRandom=random;
    for(const auto& placement:supplyPlacements) {
        demand(!placement.ancestorHasArmor,"Static SupplyDepot ancestor Armor lacks a live provider");
        auto value=random();demand(value<=INT32_MAX,"SupplyDepot constructor requires original nonnegative rand");
        staticSupplies.push_back(std::make_unique<StaticSupply>(placement,originalSupplyInitialTime(int(value),30)));
    }
    for(size_t m=0;m<bodies.size();++m)registerVehicleSupplies(m);
    suppliesConfigured=true;
}
void JeepLiveWorld::registerVehicleSupplies(size_t m) {
    if(!supplyRandom)return;
    for(size_t n=0;n<bodies[m]->graph.model.nodes.size();++n)
        if(const auto& d=bodies[m]->graph.model.nodes[n].supply){
            auto value=supplyRandom();demand(value<=INT32_MAX,"SupplyDepot constructor requires original nonnegative rand");
            attachedSupplies.emplace_back(m,n,*d,originalSupplyInitialTime(int(value),30));
        }
}
void JeepLiveWorld::updateStaticSupplies(const std::function<void(size_t,size_t)>& updateWeapon) {
    auto update=[&](SupplyDepotState& state,ObjectNode& object,bool destroyed){
        if(object.flags&1)return;
        const double time=double(uint32_t(ticks+1))*(1.0/double(30.f));
        // Build consumer views only on an actual depot update, preserving the
        // original double-minus-float, strict-greater cadence.
        if(time-double(state.lastUpdateTime())<=double(state.definition().updateInterval))return;
        std::vector<SupplyTarget> soldiers;
        if(state.definition().workOnSoldiers&&lifecycle&&currentSoldier&&currentSoldier->healthEnabled()){
            auto& soldier=*currentSoldier;SupplyTarget target;target.object=&soldier.state().object;target.alive=player.alive;target.team=player.team;
            target.hitpoints=soldier.obstacleArmor()->hitpoints;target.maxHitpoints=soldier.obstacleArmor()->maxHitpoints;
            target.heal=[&soldier](float amount){if(amount>=0)soldier.heal(amount);else soldier.damage(-amount);};
            target.weapons=soldierSupplyWeapons();soldiers.push_back(std::move(target));
        }
        // WorldPref increments its uint32 tick before ordinary object work.
        state.update(time,destroyed,object,soldiers,state.definition().workOnVehicles?vehicleSupplyTargets(object,state.definition().radius):std::vector<SupplyTarget>{});
    };
    const auto active=drivenModel(),owner=occupiedControlNode();
    auto controlled=[&](size_t model,size_t node){return active==model&&owner&&bodies[model]->graph.modelIndex.controlOwner(node)==owner;};
    auto visit=[&](size_t model,size_t node){
        auto& body=*bodies[model];if(body.removed())return;
        if(updateWeapon)updateWeapon(model,node);
        if(body.graph.model.nodes[node].supply)for(auto& depot:attachedSupplies)if(depot.model==model&&depot.node==node)
            update(depot.state,body.graph.nodes[node]->object,body.destroyed(node));
    };
    // performHandleUpdate visits the controlled PCO subtree before ordinary
    // ObjectManager ID order. Both weapon clocks and depots participate: a
    // controlled gun must finish its update before an airfield depot refills it.
    if(active&&owner)for(size_t node=0;node<bodies[*active]->graph.nodes.size();++node)
        if(controlled(*active,node))visit(*active,node);
    for(auto& depot:staticSupplies)update(depot->state,depot->object,false);
    // The admitted creation projection constructs static objects, then vehicle
    // roots and children in preorder. Do not update controlled nodes twice.
    for(size_t model=0;model<bodies.size();++model)for(size_t node=0;node<bodies[model]->graph.nodes.size();++node)
        if(!controlled(model,node))visit(model,node);
}
SupplyHudState JeepLiveWorld::supplyHud() const {
    SupplyHudState out;if(!lifecycle||!currentSoldier)return out;
    SupplyHudPlayer p;p.alive=player.alive;p.team=player.team;p.soldier=&currentSoldier->state().object;p.controlled=p.soldier;
    if(auto model=drivenModel())if(auto owner=occupiedControlNode()){
        p.controlled=&bodies[*model]->graph.nodes[*owner]->object;
        p.controlledTemplate=bodies[*model]->graph.model.nodes[*owner].name;
        p.vehicleAmmoTypes=vehicleSupplyWeaponTypes(*model,*owner);
    }
    if(const auto* inventory=soldierInventory())if(inventory->kit())for(int slot:inventory->kit()->priority){
        auto item=inventory->items().find(slot);if(item!=inventory->items().end())p.soldierAmmoTypes.push_back(item->second->firearms().definition().ammoType);
    }
    auto add=[&](const SupplyDepotState& state,ObjectNode& object){
        const auto next=originalSupplyHud(state.definition(),object,p);out.heal|=next.heal;out.ammo|=next.ammo;out.repair|=next.repair;
    };
    for(const auto& depot:staticSupplies)add(depot->state,depot->object);
    for(const auto& depot:attachedSupplies){auto& body=*bodies[depot.model];if(!body.removed()&&!body.graph.nodes[depot.node]->object.destroyed)add(depot.state,body.graph.nodes[depot.node]->object);}
    return out;
}
void JeepLiveWorld::explode(VehicleDynamics& source,size_t index) {
    if(!damageMaterials)return;
    const auto& settings=source.armor.at(index).parameters;
    if(settings.explosionRadius<=0)return;
    ++explosions;
    ExplosionParameters explosion{source.graph.nodes[index]->object.worldPosition(),settings.explosionRadius,settings.explosionDamage,settings.explosionForce,1};
    const auto& armor=source.armor.at(index);
    // Armor::status preserves the last causing player and can-TK flag,
    // while this secondary vehicle blast has no weapon identity.
    blast(explosion,settings.explosionMaterial,nullptr,source.graph.nodes.front()->object,
        {armor.lastHitPlayer,false,armor.lastHitCanTeamKill,{}});
}
void JeepLiveWorld::blast(const ExplosionParameters& explosion,uint32_t material,const ArmorState* excludedArmor,ObjectNode& excludedRoot,DamageAttribution attribution) {
    if(weaponEvent&&explosion.radius>0){
        VehicleWeaponEvent event;
        event.kind=VehicleWeaponEvent::Kind::Blast;
        event.world.columns[3].xyz=explosion.position;event.blastRadius=explosion.radius;
        weaponEvent(event);
    }
    if(!damageMaterials)return;
    auto soldierEffect=[&](SoldierPreview& soldier){
    if(soldier.healthEnabled()&&!soldier.removed()) {
        auto* armor=soldier.obstacleArmor();
        auto p=soldier.state().object.worldPosition();auto diff=p-explosion.position;
        if(simd::length(diff)<=explosion.radius+1) {
            ExplosionExposureQueries queries;
            queries.objectBlocked=[&](V3 start,V3 direction){return scenery.explosionBlocked(start,direction)||collisions.explosionBlocked(start,direction,excludedRoot);};
            queries.terrainBlocked=[&](V3 start,V3 direction){return originalExplosionTerrainBlocked(terrain,explosion.position,start,direction);};
            ExplosionTarget sample;sample.world=soldier.state().object.worldTransform();sample.boundingRadius=1;sample.rootHasPhysics=!soldier.seated();
            sample.forceModifier=armor->parameters.explosionForceMod;sample.forceMaximum=armor->parameters.explosionForceMax;
            sample.excludedArmor=armor==excludedArmor;
            sample.soldier=SoldierExplosionInputs{originalSoldierExplosionExposure(soldier.pose(),p,explosion.position,queries),soldier.state().underWater,
                originalSoldierExplosionRadiusCut,originalSoldierExplosionUpForce};
            auto effect=originalExplosionOnObject(explosion,sample,damageMaterials->damageMod(material,40),[&](float v){
                if(friendlyFire.soldierSplash==1||attribution.player<0)return v;
                const auto* owner=damageVictim(soldier);
                return applyFriendlyFire(v,attribution.player,owner?owner->player.side():0,friendlyFire.soldierSplash);},
                [&](V3 pos){return terrain.facetedCollisionSurfaceAt(pos.x,pos.z).normal;});
            if(effect.applyAcceleration)soldier.addExplosionAcceleration(effect.acceleration,double(ticks)/30);
            if(effect.queueDamage)blastQueue.enqueue({reinterpret_cast<uintptr_t>(&soldier.state().object),effect.damage,effect.point,attribution.player,-1,-1,attribution.weaponKnown,attribution.weaponTemplate});
        }
    }
    };
    // handleExplosion0x3fe500 enumerates ObjectManager's root sphere query.
    // A PCO exit registers/queues its detached soldier; that is not a culler
    // insertion until the next grid phase. In particular DestroyOnExit runs
    // before guided return, while that transient soldier has no root handle.
    for(auto* soldier:collisions.soldierRootsInSphere(explosion.position,explosion.radius))soldierEffect(*soldier);
    auto hullEffect=[&](VehicleDynamics& target) {
        auto* a=target.armorFor(0);if(!a)return;
        auto& root=target.graph.nodes.front()->object;const auto& n=target.graph.model.nodes.front();
        ExplosionTarget sample;sample.world=root.worldTransform();sample.boundingRadius=root.boundingRadius(target.graph.context);
        sample.forceModifier=a->parameters.explosionForceMod;sample.forceMaximum=a->parameters.explosionForceMax;
        sample.excludedArmor=a==excludedArmor;
        // Nonmobile roots also have StaticPhysicsNode. It clips the queued
        // damage point through this branch, while wake/addAcceleration do nothing.
        sample.rootHasPhysics=true;
        uint32_t targetMaterial=n.properties.count("material")?uint32_t(n.scalar("material")):UINT32_MAX;
        auto effect=originalExplosionOnObject(explosion,sample,damageMaterials->damageMod(material,targetMaterial),
            [&](float v){
                if(friendlyFire.vehicleSplash==1||attribution.player<0)return v;
                return applyFriendlyFire(v,attribution.player,vehicleRootTeam(target),friendlyFire.vehicleSplash);},
            [&](V3 p){return terrain.facetedCollisionSurfaceAt(p.x,p.z).normal;});
        if(effect.applyAcceleration&&target.graph.nodes.front()->mobile) {
            // setIsAwake is unconditional, including a previous negative value.
            target.body.sleepiness=target.parameters.framesBeforeSleep;
            target.body.angular.addAcceleration(target.body.linear,effect.point-root.worldPosition(),effect.acceleration);
        }
        if(effect.queueDamage)blastQueue.enqueue({reinterpret_cast<uintptr_t>(&root),effect.damage,effect.point,attribution.player,-1,-1,attribution.weaponKnown,attribution.weaponTemplate});
    };
    // handleExplosion 0x3fe82c..0x3fe95c iterates the root PCO's station map.
    // At 0x3fe86c it tests bit 0 of the station's associated soldier before
    // querying Armor or exposure. Seatless PCO entry sets that disabled bit.
    std::map<const ObjectNode*,SoldierPreview*> stationSoldiers;
    for(auto* soldier:allSoldiers()){
        auto& object=soldier->state().object;
        for(auto* parent=object.parent;parent;parent=parent->parent){
            if(parent->templateClass!=playerControlTemplateClass)continue;
            // The seat appends its soldier on entry. After exitPlayer a corpse
            // may still be linked when the next soldier takes that station.
            // Select the most recently attached BFSoldier even if disabled.
            const auto existing=stationSoldiers.find(parent);
            if(existing==stationSoldiers.end())stationSoldiers.emplace(parent,soldier);
            else {
                for(auto* next=existing->second->state().object.sibling;next;next=next->sibling)
                    if(next==&object){existing->second=soldier;break;}
            }
            break;
        }
    }
    collisions.explosionCandidates(explosion,[&](VehicleDynamics& target) {
        hullEffect(target);
        auto& graph=target.graph;
        if(graph.nodes.front()->object.templateClass!=playerControlTemplateClass)return;
        for(const auto& station:target.controlObjectIds){
            const auto found=stationSoldiers.find(&graph.nodes[station.second]->object);
            if(found!=stationSoldiers.end()&&!(found->second->state().object.flags&1u))soldierEffect(*found->second);
        }
    });
}
const SoldierPlayerOwner* JeepLiveWorld::damagePlayer(int id)const{
    if(hostedDamagePlayers.empty())return playerOwners_.find(id);
    for(const auto* owner:hostedDamagePlayers)if(owner->player.id==id)return owner;
    return nullptr;
}
float JeepLiveWorld::applyFriendlyFire(float amount,int playerId,int targetTeam,float ratio)const{
    // GameServer::calcDamage 0x3f172c..0x3f19d4 compares the supplied
    // attacker's team with the target PCO. A remembered killer does not turn
    // environmental damage into a team hit. Splash is scaled before queuing.
    if(ratio==1||playerId<0||targetTeam<1)return amount;
    const auto* source=damagePlayer(playerId);
    return source&&source->player.side()==targetTeam?amount*ratio:amount;
}
const SoldierPlayerOwner* JeepLiveWorld::resolveDamagePlayer(ArmorState& armor,DamageAttribution& hit)const{
    // GameServer::giveDamage (0x3f13a0) substitutes exactly the player and
    // damage type for an anonymous hit. The current call supplies canTeamKill.
    // The two queued explosion branches directly invoke _giveDamage.
    if(hit.player==-1&&hit.delivery==DamageAttribution::Delivery::Direct){
        hit.player=armor.lastHitPlayer;
        hit.weaponKnown=armor.lastHitWeaponKnown;
        hit.weaponTemplate=armor.lastHitWeaponTemplate;
    }
    const auto* owner=damagePlayer(hit.player);
    if(owner)armor.rememberPlayerHit(hit.player,hit.canTeamKill,hit.weaponKnown,hit.weaponTemplate);
    return owner;
}
const SoldierPlayerOwner* JeepLiveWorld::damageVictim(const SoldierPreview& actor)const{
    if(hostedDamagePlayers.empty()){
        for(const auto& owner:playerOwners_.records())if(owner->soldier()==&actor)return owner.get();
    }else for(const auto* owner:hostedDamagePlayers)if(owner->soldier()==&actor)return owner;
    return nullptr;
}
void JeepLiveWorld::creditKill(SoldierPreview& soldier,const RespawnPlayer& attacker,const RespawnPlayer& victim,
        const DamageAttribution& attribution){
    const bool friendly=attacker.side()==victim.side();
    if(friendly&&!attribution.canTeamKill)return;
    if(playerScored)playerScored(attacker.id,attacker.team,
        unsigned(friendly?PlayerScoreEvent::TeamKill:PlayerScoreEvent::Kill));
    if(attacker.id!=victim.id){
        if(!friendly)soldier.markCreditedDeath();
        if(playerKilled)playerKilled(attacker.id,victim.id,friendly,attribution.weaponTemplate);
    }
}
void JeepLiveWorld::damageSoldier(SoldierPreview& soldier,float amount,V3 point,DamageAttribution attribution,bool fromCollision){
    if(serverGameStatus()!=1)return;
    if(replayDamageFilter&&!replayDamageFilter(soldier,amount,point,attribution,fromCollision))return;
    demand(soldier.healthEnabled(),"Soldier health is not configured");
    const bool requestHitMarker=attribution.delivery==DamageAttribution::Delivery::Direct&&attribution.player!=-1&&attribution.weaponKnown;
    const auto* victim=damageVictim(soldier);
    if(victim&&attribution.delivery==DamageAttribution::Delivery::Direct)
        amount=applyFriendlyFire(amount,attribution.player,victim->player.side(),friendlyFire.direct);
    // Only against weapons: no vest helps against a fall, the sea or the wrong side of the blue wall.
    if(const auto& armour=soldierArmour||!hostedCollisionWorld?soldierArmour:hostedCollisionWorld->soldierArmour;
       armour&&victim&&victim->player.alive&&attribution.weaponKnown&&!fromCollision)amount=armour(*victim,amount,hitHead);
    const auto* attacker=resolveDamagePlayer(*soldier.obstacleArmor(),attribution);
    if(victim&&!victim->player.alive)victim=nullptr;
    if(attacker&&victim&&victim->player.team&&requestHitMarker&&playerHitIndication)playerHitIndication(attacker->player.id);
    bindSoldierDamageFeedback(soldier);
    soldier.damageAt(amount,point,[&]{
        if(attacker&&victim)creditKill(soldier,attacker->player,victim->player,attribution);
    },fromCollision);
}
void JeepLiveWorld::bindSoldierDamageFeedback(SoldierPreview& soldier){
    std::weak_ptr<int> lifetime=damageFeedbackLifetime_;
    if(auto* armor=soldier.obstacleArmor();armor&&!armor->giveEnvironmentalDamage){
        const auto identity=reinterpret_cast<uintptr_t>(&soldier.state().object);
        armor->giveCollisionDamage=[this,lifetime,identity](const CollisionDamage& impact){
            if(lifetime.expired())return false;
            auto* actor=findSoldier(identity);
            if(!actor)return false;
            auto& world=hostedCollisionWorld?*hostedCollisionWorld:*this;
            const auto* victim=world.damageVictim(*actor);
            world.damageSoldier(*actor,impact.amount,impact.place,world.collisionAttacker(impact,victim?victim->player.side():0),true);
            return true;
        };
        armor->giveEnvironmentalDamage=[this,lifetime,armor,identity](float amount,V3 place){
            if(!lifetime.expired())if(auto* actor=findSoldier(identity)){
                damageSoldier(*actor,amount,place,{-1,false,true,{}});
                return;
            }
            armor->damage(amount);
        };
    }
    soldier.observeDamage([this,lifetime](const ObjectNode& object,float amount,V3 point,float maximum){
        if(lifetime.expired()||!playerDamageFeedback)return;
        const auto notify=[&](const SoldierPlayerOwner& owner){
            if(!owner.player.alive||!owner.soldier()||&owner.soldier()->state().object!=&object)return false;
            playerDamageFeedback(owner.player.id,originalDamageHudEvent(owner.soldier()->state().object.worldTransform(),point,amount,maximum));
            return true;
        };
        if(hostedDamagePlayers.empty()){
            for(const auto& owner:playerOwners_.records())if(notify(*owner))return;
        }else for(const auto* owner:hostedDamagePlayers)if(notify(*owner))return;
    });
}
DamageAttribution JeepLiveWorld::collisionAttacker(const CollisionDamage& impact,int victimTeam)const{
    int id=-1;
    if(auto* body=impact.source.vehicle;body&&body->graph.model.nodes.front().type=="playercontrolobject"){
        if(hostedPlacements)id=hostedPlacements->rootCollisionPlayer(body->graph,collisionWorldTime());
        else if(driving()&&&occupiedDynamics()==body&&occupiedControlNode()==0)id=player.id;
        else if(auto old=localDriverExitTime.find(body);old!=localDriverExitTime.end())
            id=collisionDriverAfterExit(-1,player.id,old->second,collisionWorldTime());
    }else if(impact.source.soldier){
        if(auto* owner=damageVictim(*impact.source.soldier))id=owner->player.id;
    }
    const auto* attacker=damagePlayer(id);
    if(attacker&&attacker->player.side()==victimTeam&&impact.source.speed&&impact.victimSpeed&&
        !collisionDriverResponsible(impact.relativeSpeed,*impact.source.speed,*impact.victimSpeed))id=-1;
    return {id,false,true,{}};
}
int JeepLiveWorld::vehicleRootTeam(const VehicleDynamics& body)const{
    if(hostedCollisionWorld)return hostedCollisionWorld->vehicleRootTeam(body);
    const auto& graph=body.graph;
    if(graph.model.nodes.front().type!="playercontrolobject")return 0;
    if(hostedPlacements)return hostedPlacements->rootTeam(graph);
    if(driving()&&&occupiedDynamics()==&body)return player.side();
    const auto& spawn=graph.model.spawnPlacement;
    return spawn&&spawn->teamOnVehicle?int(graph.model.team):0;
}
void JeepLiveWorld::damageVehicle(VehicleDynamics& body,size_t hitNode,float amount,V3 point,DamageAttribution attribution,bool fromCollision){
    if(serverGameStatus()!=1)return;
    auto* armor=body.armorFor(hitNode);if(!armor)return;
    auto& graph=body.graph;
    const bool requestHitMarker=attribution.delivery==DamageAttribution::Delivery::Direct&&attribution.player!=-1&&attribution.weaponKnown;
    if(attribution.delivery==DamageAttribution::Delivery::Direct&&attribution.player>=0&&friendlyFire.direct!=1)
        amount=applyFriendlyFire(amount,attribution.player,vehicleRootTeam(body),friendlyFire.direct);
    const auto* attacker=resolveDamagePlayer(*armor,attribution);
    if(attacker&&requestHitMarker&&playerHitIndication&&vehicleRootTeam(body))playerHitIndication(attacker->player.id);
    armor->lastHitPlace=point-graph.nodes.front()->object.worldPosition();
    const auto hitPco=graph.modelIndex.controlOwner(hitNode);
    if(hitPco&&attacker&&armor->parameters.enabled&&!armor->destroyed&&amount>0&&armor->hitpoints-amount<=.001f){
        // _giveDamage collects each live BFPlayer from this PCO's registered
        // stations and credits the attacker before Armor dispatches message 21.
        const auto crew=allSoldiers();
        for(const auto& [id,node]:body.controlObjectIds){
            (void)id;if(!graph.modelIndex.contains(*hitPco,node))continue;
            for(auto* soldier:crew){
                if(!soldier->seated()||soldier->dead())continue;
                const auto seat=graph.findIndex(*soldier->state().object.parent);
                if(!seat||graph.modelIndex.controlOwner(*seat)!=node)continue;
                const auto* victim=damageVictim(*soldier);
                if(victim&&victim->player.alive&&victim->player.returnVehicleId==UINT32_MAX)creditKill(*soldier,attacker->player,victim->player,attribution);
            }
        }
    }
    armor->damage(amount,fromCollision);
}
void JeepLiveWorld::deliverBlastDamage() {
    blastQueue.drain([&](const ExplosionDamageRecord& record) {
        if(auto* soldier=findSoldier(record.object);soldier&&soldier->healthEnabled()&&!soldier->removed()) {
            damageSoldier(*soldier,record.damage,record.point,record.attribution());++blastDeliveries;return;
        }
        for(auto* target:bodies)if(reinterpret_cast<uintptr_t>(&target->graph.nodes.front()->object)==record.object&&!target->removed()) {
            auto* a=target->armorFor(0);if(!a||a->destroyed)return;
            damageVehicle(*target,0,record.damage,record.point,record.attribution());++blastDeliveries;return;
        }
    });
}
SoldierPlayerOwner& JeepLiveWorld::registerUnspawnedPlayer(RespawnPlayer initial) {
    demand(!initial.alive&&initial.requestedGroup==0,"Independent admission requires an actual unspawned player");
    return playerOwners_.add(initial,true);
}
void JeepLiveWorld::configureLifecycle(SoldierSpawnCatalog catalog,int team,std::optional<float> fixedRespawnDelay) {
    spawns=std::move(catalog);player.team=team;player.alive=true;lifecycle=true;
    for(auto& point:spawns.points)if(point.vehicle>=0)point.vehicleInstance=true;
    if(fixedRespawnDelay){
        demand(std::isfinite(*fixedRespawnDelay)&&*fixedRespawnDelay>=0&&*fixedRespawnDelay<=127,
            "Invalid temporary fixed respawn delay");
        respawnClock.waves=false;respawnClock.fixedDelay=*fixedRespawnDelay;
    }
}
void JeepLiveWorld::beginInitialSpawn(SoldierPreview& soldier) {
    demand(lifecycle&&ticks==0&&!driving(),"Initial deployment requires a new local world");
    soldier.awaitInitialSpawn();player.alive=false;player.remaining=respawnClock.joinDelay();player.requestedGroup=0;
    // createPlayer0x3e46c8: human free camera, no soldier, no kill delay.
    auto camera=spawns.preSpawnCameras.find(player.team);
    demand(camera!=spawns.preSpawnCameras.end(),"Original before-spawn camera missing");
    deathCamera.preSpawn(camera->second);message.clear();
}
bool JeepLiveWorld::chooseSpawnGroup(int group) {
    if(lifecycle&&!player.alive&&group==0){player.requestedGroup=0;return true;}
    auto i=spawns.groups.find(group);
    if(!lifecycle||player.alive||i==spawns.groups.end()||!i->second.active||i->second.team!=player.team)return false;
    player.requestedGroup=group;return true;
}
bool JeepLiveWorld::selectDeploymentTeam(SoldierPreview& soldier,int team) {
    if(!lifecycle||!spawns.teamDeployment||!spawns.soldierTemplates.count(team))return false;
    const bool firstSelection=!automaticTeamChosen;
    if(team!=player.team&&!changeTeam(soldier,team))return false;
    automaticTeamChosen=true;
    if(firstSelection&&!player.alive){
        player.remaining=0;
        nextTeamSpawnTick=eagleWorldTick();
    }
    return true;
}
bool JeepLiveWorld::changeTeam(SoldierPreview& soldier,int team) {
    if(!lifecycle||!spawns.soldierTemplates.count(team)||team==player.team)return false;
    // BFPlayer::setTeam0x54aa54..70 clears the requested group before the
    // server changes team and killPlayer(false) runs for a living player.
    // This local host has neither ForcePlayerToTeam nor AutoBalanceTeam enabled.
    player.requestedGroup=0;player.team=team;
    if(player.alive){
        // setTeam calls killPlayer(false), not the explicit suicide command:
        // it dispatches Death but must not charge the suicide TeamKill event.
        killed(soldier);
        if(soldier.healthEnabled()&&!soldier.obstacleArmor()->destroyed)
            soldier.damageAt(soldier.obstacleArmor()->hitpoints+100000.f,{0,0,0});
    }
    return true;
}
bool JeepLiveWorld::suicide(SoldierPreview& soldier) {
    if(!lifecycle||!player.alive||!soldier.healthEnabled()||(conquest&&!conquest->playing()))return false;
    // GameServer::suicide0x3f43f0 -> killPlayer(false)0x3f453c. Capture
    // the current PCO before exit(false), then damage the primary soldier.
    // Original suicide3f4410..3f44b0 charges TeamKill6 before killPlayer
    // dispatches Death4. Team changes call killed directly instead.
    if(playerScored)playerScored(player.id,player.team,6);
    killed(soldier);
    if(!soldier.obstacleArmor()->destroyed)
        soldier.damageAt(soldier.obstacleArmor()->hitpoints+100000.f,{0,0,0});
    return true;
}
std::vector<SpawnMenuGroup> JeepLiveWorld::spawnMenuGroups() const {
    std::vector<SpawnMenuGroup> result;
    for(const auto& [id,group]:spawns.groups) {
        std::vector<SpawnMenuCentroidPoint> points;
        for(auto index:group.points) {
            auto input=spawnInputs(spawns.points.at(index));
            points.push_back({input.worldPosition,input.ancestorArmorCritical});
        }
        bool active=!spawns.eligible(id,group.team,[&](const auto& point){return spawnInputs(point);}).empty();
        result.push_back({id,group.team,active,originalSpawnMenuCentroid(points)});
    }
    return result;
}
std::optional<size_t> JeepLiveWorld::vehicleForSpawnPoint(const SoldierSpawnPoint& point) const {
    if(point.vehicle<0)return {};
    auto id=point.vehicleInstance?std::optional<size_t>(point.vehicle):latestVehicleForPlacement(size_t(point.vehicle));
    if(!id||modelRemoved(*id)||modelDefinition(*id).name!=modelDefinition(size_t(point.vehicle)).name)return {};
    return id;
}
M4 JeepLiveWorld::spawnWorld(const SoldierSpawnPoint& point) const {
    if(point.vehicleInstance)return bodies.at(point.vehicle)->graph.nodes.at(point.node)->object.worldTransform();
    if(auto id=vehicleForSpawnPoint(point))return bodies.at(*id)->graph.nodes.at(point.node)->object.worldTransform();
    return point.authoredWorld;
}
SpawnPointInputs JeepLiveWorld::spawnInputs(const SoldierSpawnPoint& point) const {
    auto w=spawnWorld(point);auto p=w.columns[3].xyz;auto surface=terrain.facetedCollisionSurfaceAt(p.x,p.z);
    SpawnPointInputs input;input.worldPosition=p;input.boundsMinimum={0,0};input.boundsMaximum={terrain.worldSize,terrain.worldSize};
    input.terrainHeight=surface.height;input.terrainMaterial=terrain.materialAt(p.x,p.z);input.waterLevel=terrain.waterLevelAt(p);input.deadlyMaterial=7;
    if(point.vehicle>=0){
        auto id=vehicleForSpawnPoint(point);input.active=id.has_value();
        if(id)input.active=bodies.at(*id)->graph.nodes.at(point.node)->spawnPointActive;
        auto owner=point.vehicleInstance?std::optional<size_t>(point.vehicle):id;
        if(owner)if(auto* armor=bodies.at(*owner)->armorFor(point.node))input.ancestorArmorCritical=armor->critical||armor->destroyed;
    }
    return input;
}
void JeepLiveWorld::killed(SoldierPreview& soldier) {
    if(lifecycle&&player.alive) {
        dropSoldierKit(driving());
        respawnClock.killed(player);
        if(spawns.teamDeployment)nextTeamSpawnTick=eagleWorldTick()+73;
        if(playerScored)playerScored(player.id,player.team,soldier.deathScoreEvent());
        auto w=driving()?occupiedDynamics().graph.nodes[*occupiedControlNode()]->object.worldTransform():soldier.state().object.worldTransform();
        auto v=driving()?occupiedDynamics().body.linear.velocity:soldier.state().physics.velocity;
        auto i=spawns.preSpawnCameras.find(player.team);deathCamera.begin(w,v,i==spawns.preSpawnCameras.end()?w.columns[3].xyz:i->second);
        soldier.setFirstPersonAnimation(false);
        if(driving()&&player.returnVehicleId!=UINT32_MAX)exitGuidedControl(localPlayerOwner(),false);
        if(driving()) {
            // killPlayer clears alive before exitVehicle(false). Its dead
            // branch calls exitPlayer (not exit), retaining exposed corpses.
            const bool destroy=occupiedPosition().definition.seatless&&(soldier.state().object.flags&1);
            if(destroy)destroySoldierObject(soldier);
            else clearOccupiedSeat();
        }
        conquestPlayerDied();
        message.clear();
    }
}
void JeepLiveWorld::updateRespawns(SoldierPreview& soldier) {
    if(!lifecycle)return;
    // Original gameStatusPlaying owns the respawn poll. World simulation
    // continues through gameStatusPreGame while its countdown is running.
    if(serverGameStatus()!=1)return;
    auto ordered=independentPlayers.empty()?std::vector<RespawnPlayer*>{&player}:playerOwners_.respawnRecords();
    auto attempt=[&](RespawnPlayer& p) {
        if(p.id!=player.id)return attemptIndependentSpawn(p);
        size_t index;
        if(spawns.teamDeployment){
            if(!automaticTeamChosen||eagleWorldTick()<nextTeamSpawnTick)return false;
            const auto group=spawns.groups.find(p.team);
            demand(group!=spawns.groups.end()&&!group->second.points.empty(),"Missing authored team spawn positions");
            const auto& points=group->second.points;
            index=points[eagleWorldTick()%points.size()]; // Local host is CE player slot zero.
        }else{
            auto choices=spawns.eligible(p.requestedGroup,p.team,[&](const auto& point){return spawnInputs(point);});
            if(choices.empty())return false;
            index=choices[originalSpawnRandom(spawnRandom)%choices.size()];
        }
        const auto& point=spawns.points.at(index);
        // The paratrooper branch precedes forced vehicle entry in spawnPlayer.
        if(point.enterOnSpawn&&!point.parachute)return false;
        auto world=spawnWorld(point);V3 velocity={0,0,0};
        if(point.vehicle>=0){auto& body=*bodies.at(latestVehicleForPlacement(size_t(point.vehicle)).value());velocity=rootTangentSpeed(world.columns[3].xyz,body.graph.nodes.front()->object.worldPosition(),body.body.linear.velocity,body.body.angular.velocity);}
        if(spawns.teamDeployment){
            for(const auto& owner:playerOwners_.records()){
                const auto* actor=owner->soldier();
                if(!actor||(owner->player.id==p.id&&respawnCount==0))continue;
                if(simd_distance_squared(world.columns[3].xyz,actor->state().object.worldPosition())<.01f)
                    world.columns[3].x+=2.f;
            }
        }else if(!point.parachute)world.columns[3].xyz=originalSoldierSpawnPosition(world);
        auto previous=soldier.respawnRetaining(world,velocity);
        if(point.parachute)soldier.finishParatrooperSpawn();
        if(previous){
            retainedSoldiers_.push_back(std::move(previous));
            if(soldierRetained)soldierRetained(*retainedSoldiers_.back());
        }
        driver.reset();pilot.reset();mounted.reset();deathCamera.end();++respawnCount;
        p.alive=true;p.requestedGroup=0;p.remaining=-9999;
        if(soldierSpawned)soldierSpawned(soldier);return true;
    };
    if(spawns.teamDeployment){
        if(!player.alive)attempt(player);
        ordered.erase(std::remove(ordered.begin(),ordered.end(),&player),ordered.end());
        if(!ordered.empty()){
            if(hostedSpawnPoll)hostedSpawnPoll(std::move(ordered),attempt);
            else respawnClock.update(1.f/30,ordered,attempt);
        }
    }else if(hostedSpawnPoll)hostedSpawnPoll(std::move(ordered),attempt);
    else respawnClock.update(1.f/30,ordered,attempt);
}
void JeepLiveWorld::updatePlayer(SoldierPreview& soldier,bool pollRespawns) {
    if(!lifecycle)return;
    if(player.alive&&soldier.dead())killed(soldier);
    if(pollRespawns)updateRespawns(soldier);
    if(deathCamera.active)deathCamera.update(1.f/30,[&](float x,float z){return terrain.facetedCollisionSurfaceAt(x,z).height;});
}
bool JeepLiveWorld::onMovingVehicle(const SoldierPreview& soldier) const {return standingOnModel(soldier).has_value();}
std::optional<size_t> JeepLiveWorld::standingOnModel(const SoldierPreview& soldier) const {
    const auto& support=soldier.state().support;if(support.terrain||!support.hasContact())return {};
    const V3 at=soldier.state().object.worldPosition();
    for(size_t model=0;model<bodies.size();++model){
        auto* body=bodies[model];
        if(body->removed()||simd::length(body->body.linear.velocity)<.2f)continue;
        auto& root=body->graph.nodes.front()->object;
        if(simd::length(root.worldPosition()-at)<root.boundingRadius(body->graph.context)+1)return model;
    }
    return {};
}
bool JeepLiveWorld::modelIsShip(size_t model) const {
    for(const auto& mount:mounts)if(mount->modelIndex==model)return mount->physics.ship();
    return false;
}
bool JeepLiveWorld::modelIsAircraft(size_t model) const {
    for(const auto& plane:planes)if(plane->modelIndex==model)return true; // every plane and helicopter is one
    for(const auto& mount:mounts)if(mount->modelIndex==model)return mount->physics.aircraft();
    return false;
}
bool JeepLiveWorld::closedSeat() const {
    if(!currentSoldier||deathCamera.active||!driving())return false;
    const auto& seat=occupiedPosition().definition;
    return !seat.seatless&&(occupiedDynamics().graph.model.nodes.at(seat.seat).seatFlags&8)==0;
}
M4 JeepLiveWorld::playerCamera(SoldierPreview& soldier) {
    if((deathCamera.active||!player.alive)&&watchCamera)if(const auto view=watchCamera(deathCamera.elapsed))return *view;
    if(deathCamera.active)return deathCamera.transformation(terrain.waterLevel,[&](float x,float z){return terrain.facetedCollisionSurfaceAt(x,z).height;});
    return driving()?cameraWorld():soldier.cameraWorld();
}
M4 JeepLiveWorld::controlledObjectWorld(SoldierPreview& soldier) {
    // BfMenu::updateHud 0x41c4cc..0x41c60c reads current PCO world pose.
    // During death/deployment that PCO is the free camera.
    if(!player.alive)return playerCamera(soldier);
    if(auto model=drivenModel())return modelWorld(*model,*occupiedControlNode());
    return soldier.state().object.worldTransform();
}
std::optional<size_t> JeepLiveWorld::drivenModel() const {if(driver)return jeeps[*driver]->modelIndex;if(pilot)return planes[*pilot]->modelIndex;if(mounted)return mounts[*mounted]->modelIndex;return {};}
M4 JeepLiveWorld::modelWorld(size_t model,size_t node) const {
    return bodies.at(model)->graph.nodes.at(node)->object.worldTransform();
}
M4 JeepLiveWorld::cameraObjectWorld() const {
    demand(driving(),"No live vehicle camera");auto& graph=occupiedDynamics().graph;
    if(personalWeaponSeat()&&currentSoldier)return currentSoldier->cameraObjectWorld();
    auto index=occupiedPosition().definition.camera;
    return originalMatrixMultiply(occupiedCamera().relative(),graph.nodes[index]->object.parent->worldTransform());
}
std::optional<std::pair<M4,M4>> JeepLiveWorld::cameraAnchor() {
    if(deathCamera.active||!driving())return std::nullopt;
    auto& graph=occupiedDynamics().graph;auto& camera=occupiedCamera();
    // cameraWorld(0)'s first-person branch: the offset and shake are local to the camera.
    if(!camera.firstPerson()||(cameraShakes&&camera.hasTransformation()))return std::nullopt;
    auto& root=graph.nodes.front()->object;
    auto* mount=graph.nodes[occupiedPosition().definition.camera]->object.parent;
    if(!mount)return std::nullopt;
    const auto mountInRoot=poseInAncestor(*mount,root);
    if(!mountInRoot)return std::nullopt;
    const auto inRoot=originalMatrixMultiply(camera.relative(),*mountInRoot);
    const bool shaken=cameraShakes&&currentSoldier;
    return std::pair<M4,M4>{root.worldTransform(),shaken?camera.applyViewOffset(inRoot,currentSoldier->cameraShakeTransform()):camera.applyViewOffset(inRoot)};
}
M4 JeepLiveWorld::cameraWorld(float seconds) {
    auto& graph=occupiedDynamics().graph;auto& camera=occupiedCamera();auto world=cameraObjectWorld();
    std::optional<M4> shake;
    if(cameraShakes&&currentSoldier&&camera.firstPerson()){
        // Camera mode3 advances disabled soldiers directly. Enabled seated
        // soldiers instead advance after rendering in BFSoldier frame update.
        if(seconds>0&&(currentSoldier->state().object.flags&1))currentSoldier->advanceCameraShake(seconds);
        shake=currentSoldier->cameraShakeTransform();
    }
    if(seconds==0&&camera.firstPerson()&&(!cameraShakes||!camera.hasTransformation()))
        return shake?camera.applyViewOffset(world,*shake):camera.applyViewOffset(world);
    auto& root=graph.nodes.front()->object;
    return camera.transformation(seconds,world,root.worldTransform(),occupiedDynamics().body.linear.velocity,
        root.boundingRadius(graph.context),terrain.waterLevelAt(root.worldPosition()),[&](float x,float z){return terrain.facetedCollisionSurfaceAt(x,z).height;},shake,tracedProjectilePosition(camera.tracedObject()));
}
void JeepLiveWorld::finishCameraFrame(float seconds){
    // PCO::handleFrameUpdate owns abandonment and submarine clocks, independently of the
    // 30Hz input/physics phase. Use registered object-ID order where present;
    // isolated physics fixtures retain their construction order.
    std::vector<std::pair<uint32_t,size_t>> pcoFrames;
    for(size_t i=0;i<bodies.size();++i){auto* body=bodies[i];
        if(body->removed()){
            unusedVehicles.erase(i); // Both wreck expiry and explicit spawner retirement.
            continue;
        }
        const auto* state=body->submarineState(0);
        if(!state||(state->settings.maximumDepth<=0&&!unusedVehicles.count(i)))continue;
        const auto id=vehicleIdentities.find(&body->graph.nodes.front()->object);
        pcoFrames.emplace_back(id==vehicleIdentities.end()?uint32_t(i):id->second.id,i);
    }
    std::stable_sort(pcoFrames.begin(),pcoFrames.end(),[](const auto& a,const auto& b){return a.first<b.first;});
    for(const auto& entry:pcoFrames){auto& body=*bodies[entry.second];
        body.submarineFrame(seconds,true,[&](size_t owner,float amount){
            damageVehicle(body,owner,amount,body.graph.nodes.at(owner)->object.worldPosition(),{});
        },[&](size_t owner,float amount){
            // damageAllAttachedSoldiers0x15864c visits live hierarchy links;
            // damage can detach a corpse, so sample children/siblings afterward.
            std::function<void(ObjectNode*)> damageAttached=[&](ObjectNode* node){
                while(node){
                    if(auto* soldier=findSoldier(reinterpret_cast<uintptr_t>(node)))
                        damageSoldier(*soldier,amount,node->worldPosition(),{});
                    damageAttached(node->child(CollisionTraversalContext{}));
                    node=node->sibling;
                }
            };
            damageAttached(&body.graph.nodes.at(owner)->object);
        },[&](float elapsed){updateUnusedVehicle(entry.second,elapsed);});
    }
    // ObjectSpawner::handleFrameUpdate runs once after rendering. Holding is
    // deliberately not a physics freeze or an extra simulation-tick update.
    if(hostedVehicleRemovalPhase)hostedVehicleRemovalPhase();
    if(vehicleSpawners.empty())spawnerHolds.frame(bodies);
    else updateVehicleSpawners(seconds); // Each spawner performs its own hold tail.
    if(cameraShakes&&currentSoldier&&!deathCamera.active&&(!driving()||occupiedCamera().firstPerson())&&!(currentSoldier->state().object.flags&1))
        currentSoldier->advanceCameraShake(seconds);
    advanceConquestFrame(seconds);
}
void JeepLiveWorld::selectCamera(VehicleCameraCommand command) {
    if(driving())occupiedCamera().selectView(command);
}
bool JeepLiveWorld::firstPersonVehicleCamera() const {
    return !driving()||occupiedCamera().firstPerson();
}
void JeepLiveWorld::toggleOutsideHud() {
    if(driving())occupiedCamera().toggleOutsideHud();
}
bool JeepLiveWorld::usesOutsideHud() const {
    return driving()&&occupiedCamera().usesOutsideHud();
}
bool JeepLiveWorld::toggle(SoldierPreview& soldier) {
    if(soldier.dead())return false;
    if(driving()&&player.returnVehicleId!=UINT32_MAX){exitGuidedControl(localPlayerOwner(),false);message.clear();return true;}
    if(driving()) {
        auto& body=occupiedDynamics();auto world=body.graph.nodes[*occupiedControlNode()]->object.worldTransform();
        if(!body.allowSubmarineExit(*occupiedControlNode())){message="Exit submerged";return false;}
        auto pose=body.eagleExitPose(*occupiedControlNode());
        if(!pose)pose=occupiedExit().resolve(world,[&](V3 start,V3 end){
            return scenery.intersectsLine(start,end)||collisions.intersectsLine(start,end,body.graph.nodes.front()->object);
        });
        if(!pose){message="Exit blocked";return false;}
        // toggleEntryPoint applies the selected old PCO's speed modifier after
        // exit/resetPhysics. Forced exits and numbered switches bypass this.
        soldier.leaveVehicleSeat(*pose,body.body.linear.velocity*occupiedExit().speedModifier);soldier.rememberVehicleExit(body.graph.nodes.front()->object);
        clearOccupiedSeat();message.clear();return true;
    }
    std::optional<size_t> chosen;size_t chosenOwner=0;int chosenKind=0;float nearest=100000;
    auto position=soldier.state().object.worldPosition();
    auto examine=[&](auto& seats,int kind){for(size_t i=0;i<seats.size();++i) {
        auto& physics=seats[i]->physics;if(physics.removed())continue;auto& graph=physics.graph;
        for(size_t n=0;n<graph.nodes.size();++n)if(graph.model.nodes[n].type=="entrypoint") {
            auto owner=validateVehicleEntry(graph,n,position,3,true,{false,
                [&](size_t index){return reservedVehicleStation(graph,index)||(hostedPlacements&&hostedPlacements->seatOccupied(graph,index));},
                [&](size_t owner)->std::optional<bool>{
                auto* a=physics.armorFor(owner);return a?std::optional<bool>{a->destroyed}:std::nullopt;}});
            if(!owner)continue;
            if(std::none_of(seats[i]->positions.begin(),seats[i]->positions.end(),[&](const auto& p){return p.definition.owner==*owner;}))continue;
            auto distance=vehicleEntryDistance(position,graph.nodes[n]->object.worldPosition(),graph.model.nodes[n].scalar("setentryradius"));
            const int rootTeam=hostedPlacements?hostedPlacements->rootTeam(graph):
                graph.model.spawnPlacement&&graph.model.spawnPlacement->teamOnVehicle?int(graph.model.team):0;
            if(distance&&*distance<nearest&&vehicleEntryTeamPermits(player.side(),rootTeam)){nearest=*distance;chosen=i;chosenOwner=*owner;chosenKind=kind;}
        }
    }};
    examine(jeeps,0);examine(planes,1);examine(mounts,2);
    if(!chosen){
        auto* requestedOccupant=hostedPlacements?hostedPlacements->occupiedEntryCandidate(position):nullptr;
        if(requestedOccupant&&hostedVehicleRequest){hostedVehicleRequest(localPlayerOwner(),*requestedOccupant);message.clear();}
        else message="Move closer to a vehicle entry point";
        // Retail's request branch neither transfers control nor stores the
        // successful-entry cooldown. Holding Use can enter once Change yields.
        return false;
    }
    if(chosenKind==2){mounted=chosen;auto& m=*mounts[*mounted];
        auto position=std::find_if(m.positions.begin(),m.positions.end(),[&](const auto& p){return p.definition.owner==chosenOwner;});
        demand(position!=m.positions.end(),"Entry has no retained mounted position");mountPosition=size_t(position-m.positions.begin());
        position->camera.resetView();soldier.attachVehicleSeat(m.physics.graph.nodes[position->definition.seat]->object,position->definition.seatless);
        applySoldierSeatAnimation(soldier,m.physics.graph,position->definition);
    }else if(chosenKind==1){pilot=chosen;auto& p=*planes[*pilot];
        auto position=std::find_if(p.positions.begin(),p.positions.end(),[&](const auto& seat){return seat.definition.owner==chosenOwner;});
        demand(position!=p.positions.end(),"Entry has no retained aircraft position");planePosition=size_t(position-p.positions.begin());
        position->camera.resetView();soldier.attachVehicleSeat(p.physics.graph.nodes[position->definition.seat]->object,position->definition.seatless);
        applySoldierSeatAnimation(soldier,p.physics.graph,position->definition);}
    else{driver=chosen;auto& j=*jeeps[*driver];
        auto position=std::find_if(j.positions.begin(),j.positions.end(),[&](const auto& p){return p.definition.owner==chosenOwner;});
        demand(position!=j.positions.end(),"Entry has no retained vehicle position");jeepPosition=size_t(position-j.positions.begin());
        position->camera.resetView();soldier.attachVehicleSeat(j.physics.graph.nodes[position->definition.seat]->object);
        applySoldierSeatAnimation(soldier,j.physics.graph,position->definition);
    }
    occupiedDynamics().graph.setStationOccupied(chosenOwner,true);
    if(hostedPlacements)hostedPlacements->setLocalSeat(occupiedDynamics().graph,chosenOwner,true);
    message.clear();return true;
}
void JeepLiveWorld::configureParticleObjects(ParticleScene& scene){
    if(auto old=emittedObjects.lock())old->disconnectWorld();
    emittedObjects=scene.emittedObjectWorld();
    if(auto owner=emittedObjects.lock()){
        owner->configureWorld(terrain,contactMaterials,&scenery,&collisions);
        owner->bindIdentities(objectIdentities);
    }
}
void JeepLiveWorld::worldStep(SoldierPreview& soldier) {
    // World mobile registration is newest-first. Only the player-owned subtree
    // is excluded; nested PCOs retain their independently registered nodes.
    const auto active=drivenModel(),owner=occupiedControlNode();
    if(effectsIntegrated)effectsIntegrated(1.f/30);
    projectileIntegrate();
    const auto ordinary=ordinarySoldiers();
    for(size_t i=ordinary.size();i-->0;)ordinary[i]->integrateRetained();
    if(hostedVehicleStep)hostedVehicleStep();
    else for(size_t i=bodies.size();i-->0;)if(active==i)bodies[i]->integrateWorldRemainder(*owner);else bodies[i]->integrate(false);
    std::vector<SoldierPreview*> gridCohort;
    if(sharedSoldierGridUpdates)gridCohort=SoldierPreview::prepareGridCohort(allSoldiers());
    scenery.beginFrame();
    auto others=allSoldiers();others.erase(std::remove(others.begin(),others.end(),&soldier),others.end());
    collisions.beginFrame(soldier,others,sharedSoldierGridUpdates?&gridCohort:nullptr);
    if(sharedSoldierGridUpdates)SoldierPreview::finishGridCohort(gridCohort);
    // Response registration appends, independently of the newest-first
    // physics list. Point gather, ordinary gather, point solve, ordinary solve.
    projectileGatherPoints();
    if(!hostedVehicleStep)for(size_t i=0;i<bodies.size();++i){scenery.beginVehicle();collisions.beginVehicle(*bodies[i]);
        if(active==i)bodies[i]->gatherWorldRemainder(*owner);else bodies[i]->gatherWorld();}
    for(auto* corpse:ordinary)corpse->gatherRetainedContacts([&](float dt){collisions.gatherSoldier(*corpse,dt);});
    projectileGatherBodies();
    projectileSolvePoints();
    if(!hostedVehicleStep){for(size_t i=0;i<bodies.size();++i)if(active==i)bodies[i]->solveWorldRemainder(*owner);else bodies[i]->solveWorld();}
    for(auto* corpse:ordinary)corpse->solveRetainedContacts();
    projectileSolveBodies();
    for(auto* corpse:ordinary)if(corpse->seated())corpse->refreshVehicleSeat();
}
void JeepLiveWorld::bindLocalSoldierObject(SoldierPreview& soldier) {
    registerLocalSoldierIdentity(soldier);
    auto* owner=playerOwners_.find(player.id);
    demand(owner&&!owner->bot,"Local soldier binding lacks its actual player");
    owner->bindLocalSoldier(soldier);currentSoldier=&soldier;
    bindSoldierDamageFeedback(soldier);
}
void JeepLiveInput::sampleVehicleButtons(VehicleTurretInput& controls) const {
    controls.fire=fire;
    controls.alternateFire=altFire;
    auto& packet=controls.packet;
    packet={};
    auto button=[&](unsigned id,bool pressed){
        if(pressed){packet.enabled|=uint64_t(1)<<id;packet.values[id]=1.f;}
    };
    button(9,soldier.jump);
    button(10,use);
    button(11,freeLook);
    button(12,soldier.walk);
    if(seat>=1&&seat<=9)button(13+seat,true);
    button(24,reload);
    button(25,pickup);
    button(28,soldier.prone);
    button(29,soldier.crouch);
    button(46,nextItem);
    button(47,previousItem);
}
void JeepLiveWorld::sampleLocalVehicleCameras(VehicleDynamics& body,size_t owner,const JeepLiveInput& in,bool aircraftControl,bool togglesMouseLook){
    if(body.removed()||body.destroyed(owner))return;
    VehicleTurretInput input;
    if(aircraftControl){
        input={in.aircraft.throttle,in.aircraft.yaw,in.aircraft.pitch,in.aircraft.roll};
    }else input={in.soldier.forward,in.soldier.strafe,in.landSea.pitch,in.landSea.roll};
    input.lookX=in.soldier.mouseX;input.lookY=in.soldier.mouseY;in.sampleVehicleButtons(input);
    // BFPlayer::handleInput filters the copied packet from the selected
    // Camera's ToggleMouseLook, independently of the PCO's control-map type.
    if(togglesMouseLook){if(in.freeLook)input.yaw=input.pitch=input.roll=0;else input.lookX=input.lookY=0;}
    for(const auto& [node,_]:body.cameraStates)if(body.graph.modelIndex.controlOwner(node)==owner)
        body.sampleCameraNode(node,input,in.freeLook,in.use,in.soldier.jump);
}
void JeepLiveWorld::updateLocalVehicleInputs(SoldierPreview& soldier,const JeepLiveInput& in) {
    // The hosted manager advances ordinary equipment. A locally controlled PCO
    // advances only its own subtree, including when a bot occupies another seat.
    const bool hosted=hostedPlacements!=nullptr;
    auto* localBody=driving()?&occupiedDynamics():nullptr;
    auto owner=occupiedControlNode();
    const bool hostedStation=hosted&&localBody;
    if(!hosted)for(auto* p:bodies)p->updateArmor(1.f/30);
    auto pilotInput=in.aircraft;
    if(in.freeLook)pilotInput.yaw=pilotInput.pitch=pilotInput.roll=0;
    if(aircraftControlExtension&&pilot&&!soldier.dead()&&owner==0){
        VehicleTurretInput controls{pilotInput.throttle,pilotInput.yaw,pilotInput.pitch,pilotInput.roll};
        aircraftControlExtension(occupiedDynamics(),controls,15,1.f/30);
        pilotInput={controls.throttle,controls.yaw,controls.pitch,controls.roll};
    }
    for(auto& p:passive){
        const bool active=driving()&&&occupiedDynamics()==p.get()&&!soldier.dead();
        if(hosted&&!active){p->controlRotations({},{});continue;}
        const auto& air=pilotInput;
        VehicleTurretInput controls=p->ship()?in.landSea:p->aircraft()?VehicleTurretInput{air.throttle,air.yaw,air.pitch,air.roll,in.soldier.mouseX,in.soldier.mouseY}:
            VehicleTurretInput{in.soldier.forward,in.soldier.strafe,0,0,in.soldier.mouseX,in.soldier.mouseY};
        in.sampleVehicleButtons(controls);
        p->controlRotations(active?occupiedControlNode():std::nullopt,controls);
        if(hostedStation&&active){
            for(size_t i=0;i<p->graph.nodes.size();++i)if(p->graph.modelIndex.controlOwner(i)==owner){
                p->updateArmorNode(i,1.f/30);
                p->updateStationNode(i,owner==0,controls);
            }
        }else if(p->tracked())p->trackedInput(active&&occupiedControlNode()==0,controls);
        else if(p->ship())p->shipInput(active&&occupiedControlNode()==0,controls);
        else if(!pilot||&planes[*pilot]->physics!=p.get())p->input(false,0,0);
    }
    if(pilot){auto& p=*planes[*pilot];const auto& air=pilotInput;
        if(!hostedStation)p.physics.aircraftInput(!soldier.dead()&&occupiedControlNode()==0,air.throttle,air.yaw,air.pitch,air.roll);}
    for(size_t i=0;i<jeeps.size();++i) {
        bool occupied=driver&&*driver==i&&!soldier.dead();auto& j=*jeeps[i];
        // Existing forward/yaw fields carry the same LandSea key channels;
        // preserve the sampled pitch/roll too (ramps and mod equipment).
        VehicleTurretInput controls{in.soldier.forward,in.soldier.strafe,in.landSea.pitch,in.landSea.roll,
            in.soldier.mouseX,in.soldier.mouseY};
        in.sampleVehicleButtons(controls);
        j.physics.controlRotations(occupied?occupiedControlNode():std::nullopt,controls);
        if(hosted&&!occupied)continue;
        if(hostedStation&&occupied){
            for(size_t n=0;n<j.physics.graph.nodes.size();++n)if(j.physics.graph.modelIndex.controlOwner(n)==owner){
                j.physics.updateArmorNode(n,1.f/30);
                j.physics.updateStationNode(n,owner==0,controls);
            }
        }else j.physics.input(occupied&&occupiedControlNode()==0,controls);
    }
}

void JeepLiveWorld::step(SoldierPreview& soldier,const JeepLiveInput& requested) {
    localHitIndicationTime=std::max(0.f,localHitIndicationTime-1.f/30);
    if(!independentPlayers.empty()){stepPlayers(soldier,requested);return;}
    demand(!sharedSoldierGridUpdates,"Shared Soldier grid phase requires the independent cohort owner");
    demand(!soldier.worldGridObjectId(),"Soldier with world grid identity requires the independent shared cohort phase");
    JeepLiveInput in=requested;
    // Independent records cannot enter simulation until the original packet
    // and multi-player phase providers are supplied. Do not silently run idle
    // stand-ins, or invoke this entire world once for each player.
    for(const auto& owner:playerOwners_.records())if(owner->bot)
        demand(!owner->player.alive&&!owner->soldier(),"Independent active player requires recovered multi-player simulation providers");
    bindLocalSoldierObject(soldier);
    soldier.observeDeath([this,&soldier]{killed(soldier);});soldier.setWorldTime(double(ticks)/30);
    updatePlayer(soldier,!hostedSpawnPoll);
    double time=double(ticks)/30;
    // Local Setup filters the chooser before server use/seat messages.
    filterArtilleryInput(in);
    // GameServer toggle gate uses double time minus last-success float >= 1.
    handleVehicleUse(soldier,in,time);
    if(in.seat&&driving()&&!personalWeaponSeat()){
        selectSeat(soldier,in.seat);
        // A vehicle position key has already been dispatched through the old
        // station's input map. The new passenger must retain the equipped item.
        if(personalWeaponSeat())in.seat=0;
    }
    soldier.advanceVehicleMessages(1.f/30);
    // Both local client prediction and authoritative server dispatch fire
    // messages before performHandleUpdate's ordinary child walk.
    if(driving()&&!soldier.dead()) {
        auto look=in.soldier;look.fire=in.fire;look.alternateFire=in.altFire;
        const auto& seat=occupiedPosition().definition;
        soldier.updateMountedLook(look,seat.seatless?SoldierSeatLook{}:
            SoldierSeatLook::load(occupiedDynamics().graph.model.nodes.at(seat.seat).properties));
    }
    auto* beforeWeaponControl=playerControlledObject(player.id);
    auto* cameraInputBody=driving()&&!soldier.dead()?&occupiedDynamics():nullptr;
    const auto cameraInputOwner=occupiedControlNode();
    const bool cameraInputAir=occupiedControlMap()==VehicleControlMap::Air;
    const bool cameraInputToggle=cameraInputBody&&occupiedCamera().togglesMouseLook();
    weaponInput(in);
    // PCO::handlePlayerInput 0x158214..0x158284 updates weapon deviation
    // before collected Camera/rotation children. The callback still belongs
    // to this retained PCO if a synchronous shot transferred player control.
    if(cameraInputBody)sampleLocalVehicleCameras(*cameraInputBody,*cameraInputOwner,in,cameraInputAir,cameraInputToggle);
    auto normalInput=in;
    if(beforeWeaponControl!=playerControlledObject(player.id)){
        // fireBarrel entered a newly created PCO. Its constructor input is
        // still zero until the next player packet; ordinary update follows
        // the current controlled object after the old input callback returns.
        normalInput={};
    }
    updateLocalVehicleInputs(soldier,normalInput);
    updateWinches(normalInput);
    if(enginesUpdated)enginesUpdated();
    // Server input precedes performHandleUpdate. Sample the new throw's full
    // delay and previous once-latches before FireArms advances either clock.
    auto infantryInput=in.soldier;
    if(!driving())prepareSoldierWeaponInput(infantryInput,in.fire,in.altFire);
    // performHandleUpdate0x417d70..0x417e1c updates the controlled PCO,
    // then its soldier, before descending into ordinary weapon children.
    if(soldier.seated())soldier.updateMountedNormal(1.f/30);
    if(soldier.removed()&&soldier.healthEnabled()&&soldier.obstacleArmor()->destroyed)destroySoldierObject(soldier);
    for(auto& corpse:retainedSoldiers_){
        corpse->setWorldTime(double(ticks)/30);corpse->updateRetainedNormal(1.f/30);
        if(corpse->removed())destroySoldierObject(*corpse);
    }
    weaponUpdate();
    updateVehicleSonars(1.f/30);
    if(sceneAnimation)sceneAnimation->updateNormal(1.f/30);
    if(sceneryUpdated)sceneryUpdated();
    if(projectileEnginesUpdated)projectileEnginesUpdated();
    if(effectsUpdated)effectsUpdated(1.f/30);
    if(driving()) {
        auto& body=occupiedDynamics();auto owner=*occupiedControlNode();
        body.integratePlayer(owner);worldStep(soldier);
        if(!hostedPlacements){scenery.beginVehicle();collisions.beginVehicle(body);body.collidePlayerOwner(owner);}
        if(soldier.seated())soldier.refreshVehicleSeat();
    }else if(soldier.removed()) {
        // clearWorld destroys the PCO without an armor-damage death. Its
        // disabled soldier no longer participates in player physics, while
        // ordinary world updates continue through the end-game states.
        worldStep(soldier);
    }else if(soldier.seated()) {
        // A dead seat occupant is no longer the player's controlled subtree.
        // Its parent vehicle participates in the normal world physics order.
        worldStep(soldier);if(soldier.seated())soldier.refreshVehicleSeat();
    }else {
        soldier.stepInput(infantryInput,[&]{worldStep(soldier);},[&](float dt){collisions.gatherSoldier(dt);});
    }
    // The listen server polls all players once after simulation, before damage delivery.
    if(hostedSpawnPoll)updateRespawns(soldier);
    // gameStatusPlaying: swap then drain after the physics/collision phases.
    // Deaths during this delivery enqueue into the NEXT simulation frame.
    deliverBlastDamage();
    // GameServer's living-player combat-area check follows deferred blast damage.
    if(lifecycle)updatePlayerCombatArea(player,soldier,combatArea);
    advanceConquestTickets(soldier,1.f/30);
    if(!hostedVehicleStep)for(auto* p:bodies)p->finishFrame();
    projectileFinish();++ticks;
    if(roundRules)roundRules(soldier,requested);

}
void JeepLiveWorld::update(double dt,SoldierPreview& soldier,const std::function<JeepLiveInput(bool)>& sample) {
    demand(std::isfinite(dt)&&dt>=0&&bool(sample),"Invalid live vehicle clock");elapsed+=dt;
    auto poll=cadence.poll(elapsed,[&]{return elapsed;});
    for(unsigned i=0;i<serverSimulationFrames(poll.samples);++i){
        step(soldier,sample(driving()));
        if(replayTickFinished)replayTickFinished();
    }
    soldier.visualUpdate(float(dt));
}
}
