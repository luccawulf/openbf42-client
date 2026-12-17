// SPDX-License-Identifier: GPL-3.0-or-later
#include "willy_ground_physics.hpp"
#include "soldier_terrain.hpp"
namespace bf {
namespace {
bool carEngine(const VehicleNode& n){
    auto type=n.properties.find("setenginetype");
    return n.type=="engine"&&type!=n.properties.end()&&canonical(type->second)=="c_etcar";
}
size_t firstCarEngine(const VehicleModel& model){
    std::optional<size_t> engine;VehicleModelIndex index(model);
    for(size_t i=0;i<model.nodes.size();++i)if(model.nodes[i].type=="engine"){
        const auto type=canonical(model.nodes[i].properties.at("setenginetype"));
        if(type!="c_etcar"&&type!="c_etship"&&type!="c_etplane")
            throw std::runtime_error("Car assembly has an unbound engine component: "+model.name+"/"+model.nodes[i].name+" "+type);
        demand(index.controlOwner(i)==0,"Car engine requires root PCO ownership");
        if(carEngine(model.nodes[i])&&!engine)engine=i;
    }
    demand(bool(engine),"Car provider has no authored c_ETCar component");return *engine;
}
float scalar(const VehicleNode& n,const char* key,float fallback){return n.properties.count(key)?n.scalar(key):fallback;}
}
size_t WillyGroundPhysics::engineNode() const{return engineNode_;}
bool WillyGroundPhysics::hasCarEngine(const VehicleModel& model){return std::any_of(model.nodes.begin(),model.nodes.end(),carEngine);}
WillyGroundPhysics::WillyGroundPhysics(const VehicleModel& model,const std::map<std::string,Mesh>& meshes,
    const Terrain& t,const ContactMaterials& m):VehicleDynamics(model,meshes,t),
    engineNode_(firstCarEngine(model)),
    carEngines{{engineNode_,CarEngine(CarEngineSettings::load(model.nodes.at(engineNode_)))}},engine(carEngines.at(engineNode_)),
    terrain(t),materials(m) {
    criticalDamage=[this](size_t i){criticalMessage(i);};
    demand(graph.nodes.front()->mobile,"Car provider requires a mobile root");
    body.linear.position=model.world.columns[3].xyz;
    nodeSleepiness.assign(model.nodes.size(),100);
    for(size_t index=0;index<model.nodes.size();++index) {
        const auto& n=model.nodes[index];
        demand(n.type!="landinggear","Car provider has an unbound landing-gear component");
        if(n.type=="wing")wings.emplace(index,PassiveVehicleWing::load(n));
        if(n.type=="floatingbundle")floaters.emplace(index,PassiveVehicleFloater::load(n));
        if(n.type=="engine"){
            if(carEngine(n)){if(index!=engineNode_)carEngines.emplace(index,CarEngine(CarEngineSettings::load(n)));}
            else if(canonical(n.properties.at("setenginetype"))=="c_etplane")airEngines.emplace(index,AircraftEngine(n));
            else waterEngines.emplace(index,ShipVehicleEngine(n));
            if(auto it=carEngines.find(index);it!=carEngines.end())it->second.configure(n);
        }
        demand(n.type!="spring"||graph.nodes[index]->hasResponse,
            "Car spring without a response component is not connected");
        if(!graph.nodes[index]->hasResponse)continue;
        uint8_t grip=1;
        if(n.type=="spring") {
            grip=VehicleSpring::initialGrip(n);
            demand(n.parent>=0&&graph.resolvedMesh(index),"Car spring requires its parent and response geometry");
            if(grip&4){
                int ancestor=n.parent;while(ancestor>=0&&model.nodes[size_t(ancestor)].type!="engine")ancestor=model.nodes[size_t(ancestor)].parent;
                demand(ancestor>=0,"Driven car wheel has no matching ancestor engine");
            }
            springs.emplace(index,VehicleSpring{n.relative.columns[3].xyz,V3{0,0,0},n.scalar("setstrength"),n.scalar("setdamping")});
        }
        responses.emplace(index,VehicleResponse(grip));
    }
    for(size_t i=0;i<model.nodes.size();++i)if(model.nodes[i].type=="rotationalbundle") {
        const auto owner=graph.modelIndex.controlOwner(i);
        demand(bool(owner),"Car rotational component has no established PCO owner");
        const auto& n=model.nodes[i];
        const auto binding=n.properties.find(n.properties.count("setinputtoyaw")?"setinputtoyaw":"setinputtoroll");
        const bool resettingSteering=*owner==0&&binding!=n.properties.end()&&canonical(binding->second)=="c_piyaw"&&
            scalar(n,"setautomaticreset",0)!=0&&!n.properties.count("setinputtopitch")&&originalLesserYawAtSpeed(n)==0;
        if(!resettingSteering){
            // PCO::init prunes other PCOs from its collected input subtree.
            // A gunner's rotation is an ordinary RotationalBundle, not wheel
            // steering merely because its ancestor hull has a car engine.
            stationRotations.emplace(i,VehicleTurret::load(model.nodes[i]));
            continue;
        }
        auto axis=n.properties.count("setinputtoyaw")?0u:2u;
        demand(canonical(n.properties.at(axis==0?"setinputtoyaw":"setinputtoroll"))=="c_piyaw","Unsupported trial steering input");
        demand(!n.properties.count("setpivotposition")||simd::all(n.vector("setpivotposition")==V3{0,0,0}),"Unresolved steering pivot");
        steering.emplace(i,ResettingVehicleAxis::load(n,axis));
    }
}
void WillyGroundPhysics::input(bool driver,float throttle,float yaw) {
    input(driver,VehicleTurretInput{throttle,yaw});
}
void WillyGroundPhysics::input(bool driver,const VehicleTurretInput& controls) {
    // Ordinary manager updates follow the retained parent-before-child object
    // allocation order. Input sampling remains a separate PCO-owned phase.
    for(size_t i=0;i<graph.nodes.size();++i)updateStationNode(i,driver,controls);
}
void WillyGroundPhysics::controlRotations(std::optional<size_t> owner,const VehicleTurretInput& input) {
    for(auto& [i,t]:stationRotations){
        auto pco=graph.modelIndex.controlOwner(i);
        if(pco==rotationalOwner&&pco!=owner)t.leave();
    }
    if(owner)inputStationRotations(*owner,input);
    rotationalOwner=owner;
}
void WillyGroundPhysics::inputStationRotations(size_t owner,const VehicleTurretInput& input) {
    if(destroyed(owner))return;
    for(auto& [i,t]:stationRotations)if(graph.modelIndex.controlOwner(i)==owner){
        auto* a=armorFor(i);t.input(input,a&&a->critical);
    }
    for(auto& [i,f]:floaters)if(graph.modelIndex.controlOwner(i)==owner){
        auto* a=armorFor(i);f.input(input,a&&a->critical);
    }
}
void WillyGroundPhysics::leaveStationRotation(size_t node) {
    if(auto found=stationRotations.find(node);found!=stationRotations.end())found->second.leave();
}
std::optional<float> WillyGroundPhysics::rotationSoundModifier(size_t node) const {
    if(removed())return 0;
    if(auto found=stationRotations.find(node);found!=stationRotations.end())return found->second.soundModifier();
    return {};
}
void WillyGroundPhysics::integrate(bool driver) {
    if(driver)integratePlayer(0);
    else if(!removed())graph.visitWorldPhysics(std::nullopt,[&](size_t i){integrateNode(i);});
}
void WillyGroundPhysics::integratePlayer(size_t owner) {
    if(removed())return;
    for(auto i:graph.playerPhysicsOrder(owner))if(!(graph.nodes[i]->object.flags&1))integrateNode(i);
}
void WillyGroundPhysics::integrateWorldRemainder(size_t owner) {
    if(!removed())graph.visitWorldPhysics(owner,[&](size_t i){integrateNode(i);});
}
void WillyGroundPhysics::gatherWorldRemainder(size_t owner) {
    if(!removed())graph.visitWorldResponses(owner, [&](size_t i){gather(i);});
}
void WillyGroundPhysics::solveWorldRemainder(size_t owner) {
    if(!removed())graph.visitWorldResponses(owner, [&](size_t i){solve(i);});
}
void WillyGroundPhysics::gatherWorld() {
    if(!removed())graph.visitWorldResponses(std::nullopt, [&](size_t i){gather(i);});
}
void WillyGroundPhysics::solveWorld() {
    if(!removed())graph.visitWorldResponses(std::nullopt, [&](size_t i){solve(i);});
}
void WillyGroundPhysics::collidePlayer(){collidePlayerOwner(0);}
void WillyGroundPhysics::collidePlayerOwner(size_t owner){
    if(removed())return;
    for(auto index:graph.playerCollisionOrder(owner)){gather(index);solve(index);}
}
void WillyGroundPhysics::finishFrame(){body.linear.position=graph.nodes.front()->object.worldPosition();++frames;}
bool WillyGroundPhysics::braking() const{
    for(const auto& entry:carEngines)if(entry.second.braking)return true;
    return false;
}
VehicleEngineState WillyGroundPhysics::engineState(size_t node) const {
    if(auto i=carEngines.find(node);i!=carEngines.end())return {i->second.running,i->second.rpm};
    if(auto i=waterEngines.find(node);i!=waterEngines.end())return {i->second.state.running,i->second.state.rpm};
    if(auto i=airEngines.find(node);i!=airEngines.end())return {i->second.state.running,i->second.state.rpm};
    throw std::runtime_error("Car audio binding is not an authored engine component");
}
void WillyGroundPhysics::step() {
    input(false,0,0);integrate(false);if(scenery)scenery->beginFrame();
    gatherWorld();solveWorld();finishFrame();
}
void WillyGroundPhysics::stepOccupied(float throttle,float yaw) {
    input(true,throttle,yaw);integratePlayer(0);integrateWorldRemainder(0);
    if(scenery)scenery->beginFrame();
    gatherWorldRemainder(0);solveWorldRemainder(0);collidePlayer();finishFrame();
}
void WillyGroundPhysics::updateStationNode(size_t index,bool driver,float throttle,float yaw) {
    updateStationNode(index,driver,VehicleTurretInput{throttle,yaw});
}
void WillyGroundPhysics::updateStationNode(size_t index,bool driver,const VehicleTurretInput& controls) {
    if(removed())return;
    updateSpringEffects(index);
    auto* armor=armorFor(index);const bool disabled=armor&&(armor->critical||armor->destroyed);
    if(auto it=carEngines.find(index);it!=carEngines.end()){
        auto& e=it->second;e.setOccupied(driver,disabled);
        e.sampleInput(controls);e.updateControls(1.f/30);
    }else if(auto it=waterEngines.find(index);it!=waterEngines.end()){
        auto& e=it->second;const bool wasRunning=e.state.running;e.state.setOccupied(driver,disabled);
        if(wasRunning&&!e.state.running)e.clearInput();
        if(driver)e.input(controls);e.update(1.f/30);
    }else if(auto it=airEngines.find(index);it!=airEngines.end()){
        it->second.input(controls,driver,disabled,1.f/30);
    }
    if(auto it=wings.find(index);it!=wings.end()){
        const auto& source=graph.model.nodes[index];
        if(driver){auto binding=source.properties.find("setinputtopitch");
            float value=binding==source.properties.end()?0:controls.value(binding->second);
            wingInputs[index]=disabled?float(.2*double(value)):value;}
        auto& node=graph.nodes[index]->object;
        node.relative=it->second.inputUpdate(node.parent->worldTransform(),source.relative,1.f/30,wingInputs[index]);
        node.updatePoseFlags(0x00500020);
    }
    const auto yaw=controls.yaw;
    if(auto it=steering.find(index);it!=steering.end()){
        // CarControl stores unclamped turn (0x62dc30..62dc38), transported
        // through the original +/-16 action codec. RotationalBundle samples
        // it directly (0x193050..19306c); calculateAndClipAngle applies the
        // authored acceleration, remembered-input policy and ANGLE limits.
        // A keyboard-sized input restriction here stopped valid bot turns.
        if(!std::isfinite(yaw))throw std::runtime_error("Non-finite car steering input: "+
            graph.model.name+"/"+graph.model.nodes[index].name+" yaw="+std::to_string(yaw));
        auto& axis=it->second;
        axis.update(driver?yaw:0,1.f/30);auto& node=graph.nodes[index]->object;
        auto angles=V3{0,0,0};angles[graph.model.nodes[index].properties.count("setinputtoyaw")?0:2]=axis.angle;
        auto rotation=placementTransform(V3{0,0,0},angles);
        node.relative=originalMatrixMultiply(rotation,graph.model.nodes[index].relative);node.updatePoseFlags(0x00500020);
    }
    if(auto it=stationRotations.find(index);it!=stationRotations.end()){
        const auto pose=it->second.update(1.f/30,body.linear.velocity);
        if(it->second.changed){auto& node=graph.nodes[index]->object;node.relative=pose;node.updatePoseFlags(0x00500020);}
    }
    if(auto it=floaters.find(index);it!=floaters.end())it->second.normalUpdate(1.f/30,graph.nodes[index]->object.parent!=nullptr);
    updateCameraNode(index,1.f/30);
}
void WillyGroundPhysics::attachFixedScenery(const Scene& scene) {
    scenery=std::make_unique<VehicleStaticContacts>(scene,terrain.worldSize);
}
void WillyGroundPhysics::integrateNode(size_t index) {
    constexpr float dt=1.f/30;auto& root=graph.nodes.front()->object;
    auto apply=[&](const PassiveVehicleForce& force){
        if(force.wake)body.sleepiness=parameters.framesBeforeSleep;
        if(force.apply)body.angular.addAcceleration(body.linear,force.point-root.worldPosition(),force.acceleration);
    };
    auto& node=graph.nodes[index]->object;
    if(springs.count(index)) {
        // Error/history is sampled even when the root is asleep.
        auto force=springs.at(index).update(node.parent->worldTransform(),root.worldPosition(),node.worldPosition(),parameters.gravity,dt);
        nodeSleepiness[index]=body.sleepiness;
        if(!body.sleeping()) {
            node.relative=matrix_identity_float4x4;node.relative.columns[3].xyz=springs.at(index).rest;
            node.updatePoseFlags(0x00500020);
            body.angular.addAcceleration(body.linear,force.arm,force.acceleration);
        }
    }else if(auto it=wings.find(index);it!=wings.end()) {
        nodeSleepiness[index]=body.sleepiness;
        apply(it->second.physics(root.worldTransform(),node.parent->worldTransform(),graph.model.nodes[index].relative,
            node.relativeTransform().columns[3].xyz,body.linear.velocity,body.angular.velocity,parameters.gravity,terrain.waterLevelAt(node.worldPosition()),parameters.wind));
    }else if(auto it=floaters.find(index);it!=floaters.end()) {
        const auto parent=graph.index(*node.parent);
        const auto& p=graph.model.nodes[parent];
        if(terrain.seaMoves){ // as PassiveVehiclePhysics: an amphibious car left in the water floats with it
            const float water=terrain.waterLevelAt(node.worldPosition());const auto [last,first]=floaterWater.emplace(index,water);
            if(!first&&std::fabs(water-last->second)>.01f){
                if(it->second.reaches(node.worldPosition().y,std::max(water,last->second))&&body.sleepiness>=0)body.sleepiness=parameters.framesBeforeSleep;
                last->second=water;
            }
        }
        apply(it->second.physics(node.worldPosition(),terrain.waterLevelAt(node.worldPosition()),body.sleepiness,[&]{return graph.physicsBounds(parent);},
            scalar(p,"drag",parameters.drag),scalar(p,"mass",parameters.mass),
            rootTangentSpeed(node.worldPosition(),root.worldPosition(),body.linear.velocity,body.angular.velocity).y,parameters.gravity));
        nodeSleepiness[index]=body.sleepiness;
    }else if(auto* e=componentEngine(index)) {
        if(std::fabs(e->rpm)<.05000000074505806f)nodeSleepiness[index]=body.sleepiness;
        body.engineWake(e->rpm,parameters.framesBeforeSleep);
        if(auto it=waterEngines.find(index);it!=waterEngines.end()){
            auto force=it->second.physics(node.worldTransform(),body.linear.velocity,terrain.waterLevelAt(node.worldPosition()));force.wake=false;apply(force);
            engineVisuals.update(index,e->rpm);
        }else if(auto it=airEngines.find(index);it!=airEngines.end()){
            auto force=it->second.physics(node.worldTransform(),body.linear.velocity,terrain.waterLevelAt(node.worldPosition()));force.wake=false;apply(force);
            engineVisuals.update(index,e->rpm);
        }
    }
    else if(index==0) {
        integrateRoot(dt);
        nodeSleepiness[index]=body.sleepiness;
    }
    else nodeSleepiness[index]=body.sleepiness;
    // Other mobile children only clear their private force accumulators;
    // the trial never writes those accumulators (0x36268..0x362f4).
}
void WillyGroundPhysics::gather(size_t index) {gatherNode(index,nodeSleepiness[index],terrain,materials,scenery.get());}
CarEngine* WillyGroundPhysics::componentEngine(size_t node){
    if(auto it=carEngines.find(node);it!=carEngines.end())return &it->second;
    if(auto it=waterEngines.find(node);it!=waterEngines.end())return &it->second.state;
    if(auto it=airEngines.find(node);it!=airEngines.end())return &it->second.state;
    return nullptr;
}
void WillyGroundPhysics::clearEngineInput(size_t node){
    if(auto* e=componentEngine(node))e->clearInput();
}
CarEngine* WillyGroundPhysics::wheelEngine(size_t node){
    for(int i=graph.model.nodes.at(node).parent;i>=0;i=graph.model.nodes[size_t(i)].parent)
        if(graph.model.nodes[size_t(i)].type=="engine")return componentEngine(size_t(i));
    return nullptr;
}
void WillyGroundPhysics::criticalMessage(size_t index){
    auto& root=graph.nodes.front()->object;
    for(size_t i=0;i<graph.nodes.size();++i)if(armorFor(i)==armorFor(index)){
        if(auto* e=componentEngine(i)){e->running=false;e->disabled=true;clearEngineInput(i);}
        if(auto it=floaters.find(i);it!=floaters.end())it->second.startSinking(root.worldPosition(),graph.nodes[i]->object.worldPosition(),root.boundingRadius(graph.context));
        if(auto it=wings.find(i);it!=wings.end())it->second.critical(graph.nodes[i]->object.worldPosition(),root.worldPosition(),root.boundingRadius(graph.context),armor.at(index).lastHitPlace);
    }
}
void WillyGroundPhysics::solve(size_t index) {solveNode(index,materials,wheelEngine(index));}
}
