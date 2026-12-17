// SPDX-License-Identifier: GPL-3.0-or-later
#include "ce_drive_axes.hpp"
#include "soldier_preview.hpp"
#include "passive_vehicle_physics.hpp"
#include "willy_ground_physics.hpp"
#include "ce_truck_physics.hpp"
#include "ce_helicopter_physics.hpp"
#include "ce_airship_physics.hpp"
#include "ce_fighter_physics.hpp"
#include "mesh_landscape.hpp"
#include "finite_water_surface.hpp"
#include "sea_state.hpp"
namespace bf {
namespace {
ce::GroundQuery ceHostedGround(const Terrain& terrain) {
    return [&terrain](float x,float z)->std::optional<ce::GroundSurface>{
        if(terrain.landscape){
            const auto face=terrain.landscape->at(x,z);
            if(!face)return {};
            return ce::GroundSurface{face->height,face->normal};
        }
        const auto face=terrain.facetedCollisionSurfaceAt(x,z);
        return ce::GroundSurface{face.height,face.normal};
    };
}
ce::GroundRay ceHostedRay(const Terrain& terrain,VehicleStaticContacts* scenery,V3 center,float radius) {
    if(!terrain.landscape)return {};
    // Gather once per chassis step. Each sprung contact casts from its own
    // previous centre, including while resting on a static ship or bridge deck.
    auto surfaces=scenery?scenery->nearbyMeshes(center,radius):GridResults{};
    return [&terrain,surfaces=std::move(surfaces)](V3 start,V3 movement)->std::optional<ce::GroundHit>{
        auto land=terrain.landscape->intersect(start,movement);
        std::optional<ce::GroundHit> result;
        float nearest=INFINITY;
        if(land){result=ce::GroundHit{land->point,land->normal,land->penetration};nearest=simd_distance_squared(land->point,start);}
        for(const auto* candidate:surfaces){
            auto& object=*candidate->owner;
            if((object.flags&1)||object.destroyed||object.templateClass)continue;
            auto* mesh=object.geometry;
            if(!mesh||!mesh->faces||!mesh->vertices||!mesh->vertices->lodCount())continue;
            mesh->vertices->setLod(0);
            const auto hit=mesh->faces->query(object.worldTransform(),start,movement,0);
            if(!hit)continue;
            const float distance=simd_distance_squared(start,hit->point);
            if(distance>=nearest)continue;
            const float penetration=simd_dot(hit->normal,hit->point-(start+movement));
            if(penetration<=0)continue;
            result=ce::GroundHit{hit->point,hit->normal,penetration};nearest=distance;
        }
        return result;
    };
}
}
#include "ce_fighter_hosted.inc"
#include "ce_truck_hosted.inc"
#include "ce_helicopter_hosted.inc"
#include "ce_airship_hosted.inc"

void PassiveVehiclePhysics::checkImportedWater(V3 position,bool active){
    importedControllerActive|=active;
    if(!importedControllerActive||!eagleWaterDamageDepth||importedSank||!terrain.finiteWater)return;
    auto* hull=armorFor(0);
    const auto& root=graph.nodes.front()->object;
    if(root.parent||root.destroyed||(root.flags&1)||!hull||hull->destroyed||hull->removed)return;
    const auto surface=terrain.finiteWater->height(position.x,position.z);
    if(!surface||position.y>=*surface-*eagleWaterDamageDepth)return;
    // 444d79 passes the water destruction event to DamageVehicle. The
    // health subtraction at 4370ca–4370d9 uses the low 16 bits of that event.
    // The destruction listener runs during the damage call.
    importedSank=true;
    hull->environmentalDamage(float(0x7306b&0xffff),position);
    importedSank=hull->destroyed;
}

int PassiveVehiclePhysics::importedImpactDamage(float speedSquared) const {
    if(!importedSolidDamage)return 0;
    if(eagleHullImpactSound&&speedSquared>.5f&&speedSquared<=30.f)eagleHullImpactSound(speedSquared>7.5f?10:11);
    return ce::RigidBodySolver::solidImpactDamage(speedSquared);
}
void PassiveVehiclePhysics::importedTerrainImpact(float speedSquared,V3 point,V3 velocity,V3 angular){
    importedAngularPerTick=angular;
    const int damage=importedImpactDamage(speedSquared);
    if(damage>0)if(auto* hull=armorFor(0))
        hull->collisionDamage({0,float(damage),point,velocity,body.linear.velocity,{}});
}
bool PassiveVehiclePhysics::collision(size_t index,const ObjectContact& contact,uint64_t other,
                                      const ArmorParameters* attacker,CollisionDamageSource source,bool ownFace){
    if(!handlesOwnTerrainContacts)return VehicleDynamics::collision(index,contact,other,attacker,source,ownFace);
    ++collisionNotifications;
    if(index!=0||!other)return true;
    if(std::find(importedSolidContacts.begin(),importedSolidContacts.end(),other)!=importedSolidContacts.end())return true;
    importedSolidContacts.push_back(other);
    if(collisionSound)collisionSound(contact);
    if(!importedSolidDamage)return true;
    // The CE contact callback projects the relative centre velocity plus this
    // hull's spin about the hit point. The native host supplies metres/second.
    const V3 peerVelocity=source.vehicle?source.vehicle->body.linear.velocity:source.speed.value_or(V3{});
    constexpr float sourceScale=ce::RigidBodySolver::scale,rate=float(ce::FighterPhysics::frequency);
    float share=1;
    const float peerMass=source.vehicle&&source.vehicle->graph.nodes.front()->mobile?source.vehicle->parameters.mass:
                         source.soldier?source.soldier->collisionMass():0;
    if(peerMass>0){
        const float faceMass=ownFace?parameters.mass:peerMass;
        const float vertexMass=ownFace?peerMass:parameters.mass;
        const float vertexShare=ce::RigidBodySolver::vertexImpactShare(vertexMass,faceMass);
        share=ownFace?1.f-vertexShare:vertexShare;
    }
    const V3 relative=(body.linear.velocity-peerVelocity)*share+simd_cross(importedAngularPerTick*rate,contact.relativePoint);
    const auto projected=ce::RigidBodySolver::project(relative/(sourceScale*rate),contact.normal);
    const int damage=importedImpactDamage(simd_length_squared(projected));
    if(damage>0)if(auto* hull=armorFor(0))
        hull->collisionDamage({0,float(damage),contact.worldPoint,relative,body.linear.velocity,source});
    return true;
}

float* PassiveVehiclePhysics::importedFuelStore() const {
    if(importedTruck)return &importedTruck->physics.fuelLevel();
    if(importedFighter)return &importedFighter->physics.fuelLevel();
    if(importedHelicopter)return &importedHelicopter->physics.fuelLevel();
    return nullptr;
}
std::optional<float> PassiveVehiclePhysics::importedFuel() const {
    const auto* fuel=importedFuelStore();
    return fuel?std::optional<float>(*fuel):std::nullopt;
}
bool PassiveVehiclePhysics::addImportedFuel(float amount){
    auto* fuel=importedFuelStore();
    if(!fuel||*fuel>=1.f||!(amount>0))return false;
    *fuel=std::min(1.f,*fuel+amount);
    return true;
}
namespace {
float scalar(const VehicleNode& n,const char* name,float fallback){return n.properties.count(name)?n.scalar(name):fallback;}
CarEngineSettings stoppedGroundEngine(const VehicleNode& n) {
    // Engine constructor defaults; stopped engines hold zero RPM. Controls are
    // deliberately absent, so the car-only input controller is never invoked.
    float clutchTime=scalar(n,"setgearchangetime",1);demand(clutchTime>0,"Invalid passive engine gear-change time");
    return {{-1,1,0,0},scalar(n,"settorque",60),scalar(n,"setdifferential",10),
        0,0,clutchTime,CarEngineSettings::gearCount(n)};
}
}
PassiveVehiclePhysics::PassiveVehiclePhysics(const VehicleModel& model,const std::map<std::string,Mesh>& meshes,
    const Terrain& t,const ContactMaterials& m):VehicleDynamics(model,meshes,t),terrain(t),materials(m) {
    nodeSleepiness.assign(model.nodes.size(),100);
    for(size_t i=0;i<model.nodes.size();++i) {
        const auto& n=model.nodes[i];
        if(n.type=="wing")wings.emplace(i,PassiveVehicleWing::load(n));
        if(n.type=="floatingbundle")floaters.emplace(i,PassiveVehicleFloater::load(n));
        if(n.type=="engine") {
            auto type=canonical(n.properties.at("setenginetype"));
            if(type=="c_etplane")aircraftEngines.emplace(i,AircraftEngine(n));
            else if(type=="c_etrocket")rocketEngines.emplace(i,AircraftEngine(n));
            else if(type=="c_etship")shipEngines.emplace(i,ShipVehicleEngine(n));
            else if(type=="c_ettorpedo")torpedoEngines.emplace(i,ShipVehicleEngine(n));
            else if(type=="c_ettank")trackedEngines.emplace(i,TrackedVehicleEngine(n));
            else {demand(type=="c_etcar","Unrecovered passive engine type");groundEngines.emplace(i,CarEngine(stoppedGroundEngine(n)));}
        }
        if(n.type=="landinggear")landingGear.emplace(i,AircraftLandingGear::load(n));
        if(model.name=="corsair"&&n.type=="rotationalbundle"&&
            (n.properties.count("setinputtoyaw")||n.properties.count("setinputtopitch")||n.properties.count("setinputtoroll")))
            aircraftRotations.emplace(i,AircraftRotation::load(n));
        else if(n.type=="rotationalbundle")turrets.emplace(i,VehicleTurret::load(n));
        if(!graph.nodes[i]->hasResponse)continue;
        uint8_t grip=1;
        if(n.type=="spring") {
            grip=VehicleSpring::initialGrip(n);
            springs.emplace(i,VehicleSpring{n.relative.columns[3].xyz,V3{0,0,0},n.scalar("setstrength"),n.scalar("setdamping")});
        }
        responses.emplace(i,VehicleResponse(grip));
    }
}
bool handleVehicleEquipmentControlMessage(VehicleCollisionGraph& graph,VehicleDynamics* body,size_t i,
        int message,const std::function<void(ObjectNode&)>& dispatchChild){
    if(message<2||message>5)return false;
    auto& node=*graph.nodes.at(i);
    auto& type=graph.model.nodes.at(i).type;
    if(type=="supplydepot")return true; // SupplyDepot::handleMessage (0x1603e4) is a bare blr.
    if(type=="wing"||type=="floatingbundle"){
        demand(node.mobile,"Vehicle equipment message requires its physics node");
        return true; // Both overrides return without entering Bundle on control messages.
    }
    auto* physics=dynamic_cast<PassiveVehiclePhysics*>(body);
    auto* car=dynamic_cast<WillyGroundPhysics*>(body);
    if(body&&&body->graph!=&graph)return false;
    CarEngine* engine=nullptr;
    if(type=="engine"){
        if(car)engine=car->componentEngine(i);
        else if(physics){
            if(auto ship=physics->shipEngines.find(i);ship!=physics->shipEngines.end()){
                engine=&ship->second.state;
            }else if(auto tracked=physics->trackedEngines.find(i);tracked!=physics->trackedEngines.end()){
                engine=&tracked->second.drive;
            }else if(auto air=physics->aircraftEngines.find(i);air!=physics->aircraftEngines.end())engine=&air->second.state;
            else if(auto rocket=physics->rocketEngines.find(i);rocket!=physics->rocketEngines.end())engine=&rocket->second.state;
            else if(auto torpedo=physics->torpedoEngines.find(i);torpedo!=physics->torpedoEngines.end())engine=&torpedo->second.state;
        }
        if(!engine)return false;
        if(message==3)engine->clearInput();
    }else if(type=="spring"){
        if(!body)return false;
        // Spring::handleMessage sets the occupied bit before Bundle dispatches
        // to its children. Only the when-occupied grip mode uses this bit.
        auto response=body->responses.find(i);
        if(response!=body->responses.end()&&(response->second.grip&8)&&(message==2||message==3))
            response->second.grip=message==2?10:9;
    }else if(type=="rotationalbundle"){
        if(message==3){
            if(physics){
                if(auto t=physics->turrets.find(i);t!=physics->turrets.end())t->second.leave();
                else if(!physics->aircraftRotations.count(i))return false;
            }else if(car)car->leaveStationRotation(i);
            else return false;
            // Car steering and aircraft rotation sample the current packet
            // directly. Their angles and angular speeds survive message 3.
        }
    }else if(type!="lodobject"&&type!="sonarobject"&&type!="landinggear")return false;
    // Bundle's virtual getChild selects the current LOD. Reading sibling after
    // each message preserves attachments changed during dispatch.
    for(auto* child=node.object.child(graph.context);child;child=child->sibling)dispatchChild(*child);
    if(engine){
        // PhysicsEngine::enterPush at 4cba8 is a single blr.
        if(message==4&&!engine->disabled)engine->running=true;
        if(message==5)engine->running=false;
    }
    return true;
}
CarEngine* PassiveVehiclePhysics::wheelEngine(size_t index) {
    for(int i=graph.model.nodes.at(index).parent;i>=0;i=graph.model.nodes[i].parent) {
        if(auto it=groundEngines.find(size_t(i));it!=groundEngines.end())return &it->second;
        if(auto it=trackedEngines.find(size_t(i));it!=trackedEngines.end())return &it->second.drive;
        if(auto it=aircraftEngines.find(size_t(i));it!=aircraftEngines.end())return &it->second.state;
        if(auto it=rocketEngines.find(size_t(i));it!=rocketEngines.end())return &it->second.state;
        if(auto it=shipEngines.find(size_t(i));it!=shipEngines.end())return &it->second.state;
        if(auto it=torpedoEngines.find(size_t(i));it!=torpedoEngines.end())return &it->second.state;
        if(graph.model.nodes[i].type=="engine")return nullptr;
    }
    return nullptr;
}
TrackedVehicleEngine* PassiveVehiclePhysics::trackedWheelEngine(size_t index) {
    for(int i=int(index);i>=0;i=graph.model.nodes[i].parent) {
        if(auto it=trackedEngines.find(size_t(i));it!=trackedEngines.end())return &it->second;
        if(graph.model.nodes[i].type=="engine")return nullptr;
    }
    return nullptr;
}
void PassiveVehiclePhysics::input(bool driver,float throttle,float yaw) {
    if(tracked()){trackedInput(driver,{driver?throttle:0,driver?yaw:0,0,0,0,0});return;}
    if(ship()){shipInput(driver,{driver?throttle:0,driver?yaw:0,0,0,0,0});return;}
    demand(!driver||aircraft()||stationary()||engineLessPlayerObject(),"Passive vehicle controls are not connected");
    updateInput(driver,{driver?throttle:0,driver?yaw:0,0,0},{throttle,yaw});
}
void PassiveVehiclePhysics::aircraftInput(bool occupied,float throttle,float yaw,float pitch,float roll) {
    demand(aircraft(),"Aircraft controls require a recovered plane provider");
    AircraftInput flight=occupied?AircraftInput{throttle,yaw,pitch,roll}:AircraftInput{};
    updateInput(occupied,flight,{flight.throttle,flight.yaw,flight.pitch,flight.roll});
}
void PassiveVehiclePhysics::trackedInput(bool occupied,const VehicleTurretInput& input) {
    demand(tracked(),"Tracked controls require a recovered tracked provider");
    updateInput(occupied,{},occupied?input:VehicleTurretInput{});
}
void PassiveVehiclePhysics::shipInput(bool occupied,const VehicleTurretInput& input) {
    demand(ship(),"Ship controls require a recovered ship provider");
    updateInput(occupied,{},input);
}
float PassiveVehiclePhysics::aircraftRPM() const{return aircraftEngines.empty()?0:aircraftEngines.begin()->second.state.rpm;}
float PassiveVehiclePhysics::aircraftThrottle() const{return aircraftEngines.empty()?0:aircraftEngines.begin()->second.state.settings.throttle.angle/aircraftEngines.begin()->second.state.settings.throttle.maximum;}
void PassiveVehiclePhysics::controlRotations(std::optional<size_t> owner,const VehicleTurretInput& input) {
    if(importedAirship){
        importedAirship->piloted=owner==0&&!destroyed(0);
        importedAirship->input=input;
    }
    if(importedHelicopter){
        auto& state=importedHelicopter->input;
        state.occupied=owner==0&&!destroyed(0);
        state.throttle=input.throttle;
        state.pitch=input.pitch;
        state.roll=-input.roll;
        state.yaw=-input.yaw;
    }
    if(importedFighter){
        auto& state=importedFighter->input;
        state.occupied=owner==0&&!destroyed(0);
        state.throttle=state.occupied?input.throttle:0;
        state.pitch=state.occupied?input.pitch:0;
        state.roll=state.occupied?-input.roll:0;
        state.yaw=state.occupied?-input.yaw:0;
    }
    if(importedTruck){
        importedTruck->occupied=owner==0;
        importedTruck->throttle=owner==0?input.throttle:0;
        importedTruck->turn=owner==0?input.yaw:0;
    }
    for(auto& [i,t]:turrets){
        auto pco=graph.modelIndex.controlOwner(i);
        if(pco==rotationalOwner&&pco!=owner)t.leave();
    }
    if(owner)inputStationRotations(*owner,input);
    rotationalOwner=owner;
}
void PassiveVehiclePhysics::inputStationRotations(size_t owner,const VehicleTurretInput& input){
    if(destroyed(owner))return;
    for(auto& [i,t]:turrets)if(graph.modelIndex.controlOwner(i)==owner){
        auto* a=armorFor(i);t.input(input,a&&a->critical);
    }
    for(auto& [i,f]:floaters)if(graph.modelIndex.controlOwner(i)==owner){
        auto* a=armorFor(i);f.input(input,a&&a->critical);
    }
}
void PassiveVehiclePhysics::updateInput(bool occupied,const AircraftInput& input,const VehicleTurretInput& trackInput) {
    if(removed())return;
    // ObjectManager's update map is ordered by Object ID (0x1a22d8,0x1a2374).
    // This retained authored tree follows parent-before-child construction.
    for(size_t i=0;i<graph.model.nodes.size();++i)updateInputNode(i,occupied,input,trackInput);
}
std::optional<bool> PassiveVehiclePhysics::toggleManualLandingGear(){
    for(const auto& [index,gear]:landingGear){
        if(graph.modelIndex.controlOwner(index)!=0)continue;
        const auto& axes=gear.rotation.axes;
        if(std::any_of(axes.begin(),axes.end(),[](const auto& axis){
            return axis.maxSpeed!=0&&(axis.acceleration!=0||axis.constantRotation!=0);
        })){
            manualGearRetract=!manualGearRetract.value_or(gear.retract);
            return manualGearRetract;
        }
    }
    return {};
}
void PassiveVehiclePhysics::updateStationNode(size_t i,bool driver,const VehicleTurretInput& input){
    if(!removed())updateInputNode(i,driver,{input.throttle,input.yaw,input.pitch,input.roll},input);
}
void PassiveVehiclePhysics::updateInputNode(size_t i,bool occupied,const AircraftInput& input,const VehicleTurretInput& trackInput){
    updateSpringEffects(i);
    auto& node=graph.nodes[i]->object;
    const auto& source=graph.model.nodes[i];bool changed=false;
    if(auto tracked=trackedEngines.find(i);tracked!=trackedEngines.end()) {
        auto& e=tracked->second;auto* a=armorFor(i);auto owner=graph.modelIndex.controlOwner(i);
        const bool disabled=a&&(a->critical||a->destroyed);
        // This provider accepts only the selected root PCO. A nested gun
        // seat does not start or steer its ancestor's engine.
        e.drive.setOccupied(occupied&&owner&&*owner==0&&!destroyed(0),disabled);
        e.input(e.drive.running?trackInput:VehicleTurretInput{});e.update(1.f/30);
    }else if(auto engine=shipEngines.find(i);engine!=shipEngines.end()) {
        auto& e=engine->second;auto* a=armorFor(i);auto owner=graph.modelIndex.controlOwner(i);
        const bool driver=occupied&&owner&&*owner==0&&!destroyed(0);
        const bool wasRunning=e.state.running;e.state.setOccupied(driver,a&&(a->critical||a->destroyed));
        if(wasRunning&&!e.state.running)e.clearInput();
        if(driver)e.input(trackInput);
        e.update(1.f/30);
    }else if(auto engine=torpedoEngines.find(i);engine!=torpedoEngines.end()) {
        // The original Engine constructor already sent message4. There
        // is no player/PCO input for this autonomous flags25 branch.
        engine->second.update(1.f/30);
    }else if(auto engine=rocketEngines.find(i);engine!=rocketEngines.end()) {
        engine->second.updateAutonomous(1.f/30);
    }else if(auto engine=aircraftEngines.find(i);engine!=aircraftEngines.end()) {
        auto* a=armorFor(i);auto owner=graph.modelIndex.controlOwner(i);
        bool driver=occupied&&owner&&*owner==0&&!destroyed(0);
        if(pilotSystems.cruiseEngine&&i!=*pilotSystems.cruiseEngine)driver=false;
        engine->second.input(trackInput,driver,a&&(a->critical||a->destroyed),1.f/30);
        if(propellerStep&&(pilotSystems.cruiseEngine?i==*pilotSystems.cruiseEngine:engine==aircraftEngines.begin()))sampledPropellerInput=driver?trackInput:VehicleTurretInput{};
    }else if(auto engine=groundEngines.find(i);engine!=groundEngines.end()) {
        auto& e=engine->second;e.rpm=0;e.running=false;e.braking=false;
        if(e.clutch>0)e.clutch=std::max(0.f,e.clutch-(1.f/30)/e.settings.clutchTime);
        e.previousFeedback=e.feedback;e.feedback=0;e.feedbackCount=0;
    }else if(auto gear=landingGear.find(i);gear!=landingGear.end()) {
        float rpm=gear->second.downRPM;
        for(int ancestor=source.parent;ancestor>=0;ancestor=graph.model.nodes[ancestor].parent)
            if(auto e=aircraftEngines.find(size_t(ancestor));e!=aircraftEngines.end()){rpm=e->second.state.rpm;break;}
        auto p=node.worldPosition();float height=p.y-std::max(terrain.facetedCollisionSurfaceAt(p.x,p.z).height,terrain.waterLevelAt(p));
        node.relative=gear->second.update(height,rpm,1.f/30,body.linear.velocity,
            manualGearRetract&&graph.modelIndex.controlOwner(i)==0?manualGearRetract:std::nullopt);changed=gear->second.rotation.changed;
    }else if(auto wing=wings.find(i);wing!=wings.end()) {
        float value=0;if(auto binding=source.properties.find("setinputtopitch");binding!=source.properties.end())value=input.value(binding->second);
        if(ship()){
            auto owner=graph.modelIndex.controlOwner(i);
            if(occupied&&owner&&*owner==0&&!destroyed(0)){
                auto binding=source.properties.find("setinputtopitch");
                float sampled=binding==source.properties.end()?0:trackInput.value(binding->second);
                auto* a=armorFor(i);shipWingInputs[i]=a&&a->critical?float(.2*double(sampled)):sampled;
            }
            // Wing overrides message dispatch and does not clear sampled
            // input on exit. A later actual zero input centers the rudder.
            value=shipWingInputs[i];
        }
        node.relative=wing->second.inputUpdate(node.parent->worldTransform(),source.relative,1.f/30,value);changed=true;
    }else if(auto rotation=aircraftRotations.find(i);rotation!=aircraftRotations.end()) {
        V3 values={0,0,0};const char* keys[]={"setinputtoyaw","setinputtopitch","setinputtoroll"};
        for(unsigned axis=0;axis<3;++axis)if(auto binding=source.properties.find(keys[axis]);binding!=source.properties.end())values[axis]=input.value(binding->second);
        node.relative=rotation->second.update(values,1.f/30,body.linear.velocity);changed=rotation->second.changed;
    }else if(auto turret=turrets.find(i);turret!=turrets.end()){
        auto pose=turret->second.update(1.f/30,body.linear.velocity);changed=turret->second.changed;
        if(changed)node.relative=pose;
    }
    if(changed)node.updatePoseFlags(0x00500020);
    if(auto floater=floaters.find(i);floater!=floaters.end())floater->second.normalUpdate(1.f/30,node.parent!=nullptr);
    updateCameraNode(i,1.f/30);
    if(auto r=responses.find(i);r!=responses.end()&&(r->second.grip&8))r->second.grip=occupied?10:9;
}
void PassiveVehiclePhysics::integrate(bool driver) {
    demand(!driver||aircraft()||stationary()||tracked()||ship()||engineLessPlayerObject(),"Passive vehicle controls are not connected");
    if(driver)integratePlayer(0);
    else if(!removed())graph.visitWorldPhysics(std::nullopt,[&](size_t i){integrateNode(i);});
}
void PassiveVehiclePhysics::integratePlayer(size_t owner) {
    if(removed())return;
    for(auto i:graph.playerPhysicsOrder(owner))if(!(graph.nodes[i]->object.flags&1))integrateNode(i);
}
bool PassiveVehiclePhysics::glideDamagedRoot(float dt) {
    if(pilotSystems.wreckTurnRate<=0)return false;
    auto* hull=armorFor(0);
    if(!hull||(!hull->critical&&!hull->destroyed)){wreckPhase=WreckPhase::Ready;return false;}
    if(wreckPhase==WreckPhase::Impacted)return false;
    auto& root=graph.nodes.front()->object;
    const auto pose=root.worldTransform();
    const auto position=pose.columns[3].xyz;
    const size_t contacts=contactCount+collisionNotifications;
    if(wreckPhase==WreckPhase::Ready){
        if(!wreckStartsAirborne||!wreckStartsAirborne()){wreckPhase=WreckPhase::Impacted;return false;}
        wreckSpeed=simd_length(body.linear.velocity);
        if(wreckSpeed<.1f)return false;
        wreckPhase=WreckPhase::Flying;wreckRoll=0;wreckContacts=contacts;
    }else if(contacts!=wreckContacts||position.y<=std::max(terrain.waterLevelAt(position),terrain.facetedCollisionSurfaceAt(position.x,position.z).height)){
        wreckPhase=WreckPhase::Impacted;return false;
    }
    constexpr float radians=0.01745329252f;
    const auto v=body.linear.velocity;
    V3 flat={v.x,0,v.z};
    const float pitch=std::atan2(v.y,simd_length(flat));
    if(simd_length_squared(flat)<1e-8f)flat=V3{pose.columns[2].x,0,pose.columns[2].z};
    if(simd_length_squared(flat)<1e-8f)flat=V3{0,0,1};
    flat=simd_normalize(flat);
    const float turn=std::min(std::max(0.f,pitch+pilotSystems.wreckDescent*radians),dt*pilotSystems.wreckTurnRate*radians);
    const V3 direction=flat*std::cos(pitch-turn)+V3{0,std::sin(pitch-turn),0};
    const float roll=std::min(6*radians-wreckRoll,dt*2*radians);
    wreckRoll+=roll;
    const auto rotate=simd_mul(simd_quaternion(roll,direction),simd_quaternion(turn,V3{flat.z,0,-flat.x}));
    for(unsigned column=0;column<3;++column)root.world.columns[column].xyz=simd_act(rotate,pose.columns[column].xyz);
    root.updatePoseFlags(0x00500020);
    body.linear.velocity=wreckSpeed*direction;
    body.linear.position=position+body.linear.velocity*dt;
    root.setPhysicsPosition(body.linear.position);
    body.linear.acceleration=body.angular.acceleration=body.angular.velocity=V3{0,0,0};
    body.sleepiness=parameters.framesBeforeSleep;
    return true;
}
// The water at a point as this craft feels it: the swell by the size of its hull (seaSwellShare).
float PassiveVehiclePhysics::waterFor(V3 point) {
    if(terrain.seaSwell<=0)return terrain.waterLevelAt(point);
    if(swellShare<0)swellShare=floaters.empty()?1.f:seaSwellShare(graph.nodes.front()->object.boundingRadius(graph.context));
    return terrain.waterLevelAt(point,swellShare);
}
void PassiveVehiclePhysics::integrateNode(size_t i) {
    if(i==0&&handlesOwnTerrainContacts)importedSolidContacts.clear();
    constexpr float dt=1.f/30;auto& root=graph.nodes.front()->object;
    if(importedHelicopter&&i==0){stepImportedHelicopter(dt);nodeSleepiness[0]=body.sleepiness;return;}
    if(importedAirship&&i==0){stepImportedAirship(dt);nodeSleepiness[0]=body.sleepiness;return;}
    if(importedFighter&&i==0){stepImportedFighter(dt);nodeSleepiness[0]=body.sleepiness;return;}
    if(importedTruck&&i==0){stepImportedTruck(dt);nodeSleepiness[0]=body.sleepiness;return;}
    auto apply=[&](const PassiveVehicleForce& f){if(stationary())return;if(f.wake)body.sleepiness=parameters.framesBeforeSleep;
        if(f.apply){
            // PointPhysicsNode0x38750 adds linear acceleration and ignores the
            // application point. Its angular setters/adders are no-ops.
            if(pointRoot())body.linear.acceleration+=f.acceleration;
            else body.angular.addAcceleration(body.linear,f.point-root.worldPosition(),f.acceleration);
        }};
    auto& node=graph.nodes[i]->object;
    if(springs.count(i)) {
        auto force=springs.at(i).update(node.parent->worldTransform(),root.worldPosition(),node.worldPosition(),parameters.gravity,dt);
        nodeSleepiness[i]=body.sleepiness;
        if(!body.sleeping()) {
            node.relative=matrix_identity_float4x4;node.relative.columns[3].xyz=springs.at(i).rest;node.updatePoseFlags(0x00500020);
            if(pointRoot())body.linear.acceleration+=force.acceleration;
            else body.angular.addAcceleration(body.linear,force.arm,force.acceleration);
        }
    }else if(wings.count(i)) {
        nodeSleepiness[i]=body.sleepiness;
        if(!hoverMode)apply(wings.at(i).physics(root.worldTransform(),node.parent->worldTransform(),graph.model.nodes[i].relative,
            node.relativeTransform().columns[3].xyz,body.linear.velocity,body.angular.velocity,parameters.gravity,waterFor(node.worldPosition()),parameters.wind));
    }else if(floaters.count(i)) {
        const auto parent=graph.index(*node.parent);
        const auto& p=graph.model.nodes[parent];
        if(terrain.seaMoves){ // the water under a craft at rest rose, fell or swelled: it floats again
            const float water=waterFor(node.worldPosition());const auto [last,first]=floaterWater.emplace(i,water);
            if(!first&&std::fabs(water-last->second)>.01f){
                if(floaters.at(i).reaches(node.worldPosition().y,std::max(water,last->second))&&body.sleepiness>=0)body.sleepiness=parameters.framesBeforeSleep;
                last->second=water;
            }
        }
        apply(floaters.at(i).physics(node.worldPosition(),waterFor(node.worldPosition()),body.sleepiness,[&]{return graph.physicsBounds(parent);},
            scalar(p,"drag",parameters.drag),scalar(p,"mass",parameters.mass),
            rootTangentSpeed(node.worldPosition(),root.worldPosition(),body.linear.velocity,body.angular.velocity).y,parameters.gravity));
        nodeSleepiness[i]=body.sleepiness;
    }else if(graph.model.nodes[i].type=="engine") {
        nodeSleepiness[i]=body.sleepiness;
        if(auto e=aircraftEngines.find(i);e!=aircraftEngines.end()) {
            // PhysicsEngine does not wake a negatively disabled root.
            body.engineWake(e->second.state.rpm,parameters.framesBeforeSleep);
            auto force=e->second.physics(node.worldTransform(),body.linear.velocity,waterFor(node.worldPosition()));force.wake=false;
            if(pilotSystems.cruiseEngine&&!hoverMode){
                if(i==*pilotSystems.cruiseEngine)apply(force);
            }else if(!propellerStep)apply(force);
            else if(pilotSystems.cruiseEngine?i==*pilotSystems.cruiseEngine:e==aircraftEngines.begin()){
                auto replacement=propellerStep(*this,sampledPropellerInput,e->second.state.running,waterFor(node.worldPosition()),dt);
                if(replacement)for(const auto& contribution:*replacement)apply(contribution);
                else {setPropellerFactory({});apply(force);}
            }
        }else if(auto e=rocketEngines.find(i);e!=rocketEngines.end()) {
            body.engineWake(e->second.state.rpm,parameters.framesBeforeSleep);
            auto force=e->second.physics(node.worldTransform(),body.linear.velocity,waterFor(node.worldPosition()));force.wake=false;apply(force);
        }else if(auto e=trackedEngines.find(i);e!=trackedEngines.end()) {
            // c_ETTank has no propeller force. PhysicsEngine's common
            // wake branch runs before its non-propeller early return.
            body.engineWake(e->second.drive.rpm,parameters.framesBeforeSleep);
        }else if(auto e=shipEngines.find(i);e!=shipEngines.end()) {
            body.engineWake(e->second.state.rpm,parameters.framesBeforeSleep);
            auto force=e->second.physics(node.worldTransform(),body.linear.velocity,waterFor(node.worldPosition()));force.wake=false;apply(force);
        }else if(auto e=torpedoEngines.find(i);e!=torpedoEngines.end()) {
            body.engineWake(e->second.state.rpm,parameters.framesBeforeSleep);
            auto force=e->second.physics(node.worldTransform(),body.linear.velocity,waterFor(node.worldPosition()));force.wake=false;apply(force);
        }
        // PhysicsEngine's visual branch follows force and underwater RPM
        // changes, only for plane/ship engines. It has no sleep/running gate.
        if(aircraftEngines.count(i)||rocketEngines.count(i)||shipEngines.count(i)||torpedoEngines.count(i))engineVisuals.update(i,engineState(i).rpm);
    }else if(i==0) {
        if(pointRoot()){
            body.linear.position=root.worldPosition();
            originalPointPhysicsStep(body.linear,dt,parameters.gravity,parameters.gravityModifier,
                parameters.wind,parameters.drag,parameters.mass,root.boundingRadius(graph.context),parameters.immersion);
            root.setPhysicsPosition(body.linear.position);
            // PointPhysicsNode has no rotation integrator or sleep gate.
            body.angular.velocity=body.angular.acceleration=V3{0,0,0};
            return;
        }
        if(!glideDamagedRoot(dt))integrateRoot(dt);
        nodeSleepiness[i]=body.sleepiness;
    }else nodeSleepiness[i]=body.sleepiness;
}
void PassiveVehiclePhysics::integrateWorldRemainder(size_t owner) {
    if(!removed())graph.visitWorldPhysics(owner,[&](size_t i){integrateNode(i);});
}
void PassiveVehiclePhysics::gatherWorldRemainder(size_t owner) {
    if(!removed())graph.visitWorldResponses(owner, [&](size_t i){gatherNode(i,nodeSleepiness[i],terrain,materials);});
}
void PassiveVehiclePhysics::solveWorldRemainder(size_t owner) {
    if(!removed())graph.visitWorldResponses(owner, [&](size_t i){solve(i);});
}
void PassiveVehiclePhysics::gatherWorld() {
    if(!removed())graph.visitWorldResponses(std::nullopt, [&](size_t i){gatherNode(i,nodeSleepiness[i],terrain,materials);});
}
void PassiveVehiclePhysics::solveWorld() {
    if(!removed())graph.visitWorldResponses(std::nullopt, [&](size_t i){solve(i);});
}
void PassiveVehiclePhysics::solve(size_t i) {
    if(auto* tracked=trackedWheelEngine(i))solveNode(i,materials,&tracked->drive,[tracked](float x){return tracked->differentialRPM(x);});
    else solveNode(i,materials,wheelEngine(i));
}
void PassiveVehiclePhysics::collidePlayer(){
    collidePlayerOwner(0);
}
void PassiveVehiclePhysics::collidePlayerOwner(size_t owner){
    demand(aircraft()||stationary()||tracked()||ship()||engineLessPlayerObject(),"Passive vehicle has no local player provider");if(removed())return;
    for(auto i:graph.playerCollisionOrder(owner)){gatherNode(i,nodeSleepiness[i],terrain,materials);solve(i);}
}
void PassiveVehiclePhysics::finishFrame(){body.linear.position=graph.nodes.front()->object.worldPosition();++frames;}
std::optional<float> PassiveVehiclePhysics::rotationSoundModifier(size_t node) const {
    if(removed())return 0;
    if(auto it=turrets.find(node);it!=turrets.end())return it->second.soundModifier();
    return {};
}
bool PassiveVehiclePhysics::braking() const{
    for(const auto& entry:trackedEngines)if(entry.second.drive.braking)return true;
    for(const auto& entry:groundEngines)if(entry.second.braking)return true;
    return false;
}
VehicleEngineState PassiveVehiclePhysics::engineState(size_t node) const {
    demand(graph.model.nodes.at(node).type=="engine","Audio binding is not an engine component");
    auto* a=armorFor(node);const bool enabled=!(a&&(a->critical||a->destroyed));
    if(auto it=aircraftEngines.find(node);it!=aircraftEngines.end())return {it->second.state.running&&enabled,it->second.state.rpm};
    if(auto it=rocketEngines.find(node);it!=rocketEngines.end())return {it->second.state.running&&enabled,it->second.state.rpm};
    if(auto it=groundEngines.find(node);it!=groundEngines.end())return {it->second.running,it->second.rpm};
    if(auto it=trackedEngines.find(node);it!=trackedEngines.end())return {it->second.drive.running&&enabled,it->second.drive.rpm};
    if(auto it=shipEngines.find(node);it!=shipEngines.end())return {it->second.state.running&&enabled,it->second.state.rpm};
    if(auto it=torpedoEngines.find(node);it!=torpedoEngines.end())return {it->second.state.running&&enabled,it->second.state.rpm};
    throw std::runtime_error("Engine component lacks a physics provider");
}
VehicleTrackEngineState PassiveVehiclePhysics::trackEngineState(size_t node) const {
    const auto& source=graph.model.nodes.at(node);demand(source.type=="animatedbundle","Track presentation requires an AnimatedBundle");
    if(source.parent<0)return {};
    const auto parent=size_t(source.parent);float x=graph.nodes[node]->object.relativeTransform().columns[3].x;
    if(auto it=trackedEngines.find(parent);it!=trackedEngines.end())return {it->second.differentialRPM(x),it->second.drive.currentRatio()};
    if(auto it=groundEngines.find(parent);it!=groundEngines.end())return {it->second.rpm,it->second.currentRatio()};
    if(auto it=aircraftEngines.find(parent);it!=aircraftEngines.end())return {it->second.state.rpm,it->second.state.currentRatio()};
    if(auto it=rocketEngines.find(parent);it!=rocketEngines.end())return {it->second.state.rpm,it->second.state.currentRatio()};
    if(auto it=shipEngines.find(parent);it!=shipEngines.end())return {it->second.state.rpm,it->second.state.currentRatio()};
    if(auto it=torpedoEngines.find(parent);it!=torpedoEngines.end())return {it->second.state.rpm,it->second.state.currentRatio()};
    return {}; // Original absent/non-Engine immediate parent contributes zero.
}
void PassiveVehiclePhysics::criticalMessage(size_t armorIndex) {
    auto& root=graph.nodes.front()->object;
    for(auto& [i,e]:trackedEngines)if(armorFor(i)==armorFor(armorIndex)){e.drive.running=false;e.drive.disabled=true;}
    for(auto& [i,e]:aircraftEngines)if(armorFor(i)==armorFor(armorIndex)){e.state.running=false;e.state.disabled=true;}
    for(auto& [i,e]:rocketEngines)if(armorFor(i)==armorFor(armorIndex)){e.state.running=false;e.state.disabled=true;}
    for(auto& [i,e]:shipEngines)if(armorFor(i)==armorFor(armorIndex)){e.state.running=false;e.state.disabled=true;e.clearInput();}
    for(auto& [i,e]:torpedoEngines)if(armorFor(i)==armorFor(armorIndex)){e.state.running=false;e.state.disabled=true;}
    for(auto& [i,f]:floaters)if(armorFor(i)==armorFor(armorIndex))f.startSinking(root.worldPosition(),graph.nodes[i]->object.worldPosition(),root.boundingRadius(graph.context));
    for(auto& [i,w]:wings)if(armorFor(i)==armorFor(armorIndex))w.critical(graph.nodes[i]->object.worldPosition(),root.worldPosition(),root.boundingRadius(graph.context),armor.at(armorIndex).lastHitPlace);
}
}
