// SPDX-License-Identifier: GPL-3.0-or-later
#include "ai_server_spawn_selection.hpp"
#include "ai_server_passenger_frame.hpp"
#include "jeep_live.hpp"
#include "object_world_registry.hpp"
#include "ai_server_spawn_transaction.hpp"
#include "player_construction.hpp"
#include "player_control_networkable.hpp"
#include "simple_object_networkable.hpp"
#include "server_numbered_seat.hpp"
#include "player_manager.hpp"
#include "player_network_registration.hpp"
#include "vehicle_registered_weapons.hpp"
#include "vehicle_control_messages.hpp"
#include "ai_environment_runtime.hpp"
#include "ai_main_construction.hpp"
#include "ai_strategic_side.hpp"
#include "spawn_menu_state.hpp"
#include "terrain.hpp"
#include "object_grid.hpp"
#include "vehicle_entry.hpp"
#include "vehicle_seat.hpp"
#include "object_spawner_hold.hpp"
#include "passive_vehicle_physics.hpp"
#include "willy_ground_physics.hpp"
#include "vehicle_damage.hpp"
#include <limits>
#include <iostream>
namespace bf {
namespace {
size_t sideIndex(int side){
    demand(side==1||side==2,"Invalid original spawn strategic side");return size_t(side-1);
}
SpawnPointInputs pointWorldInputs(const SoldierSpawnPoint& point,const Terrain& terrain,V3 p){
    SpawnPointInputs input;input.worldPosition=p;
    input.boundsMaximum={terrain.worldSize,terrain.worldSize};input.waterLevel=terrain.waterLevelAt(p);
    input.terrainMaterial=terrain.materialAt(p.x,p.z);
    if(point.minimumHeight!=-1)input.terrainHeight=terrain.facetedCollisionSurfaceAt(p.x,p.z).height;
    return input;
}
}
SpawnPointInputs originalServerGroundSpawnInputs(const SoldierSpawnPoint& point,const Terrain& terrain){
    demand(point.vehicle<0,"Mounted spawn point requires live vehicle generation and transform");
    demand(!point.enterOnSpawn&&!point.aiEnterOnSpawn,"Ground enter-on-spawn requires live BFfindEntryPoint");
    return pointWorldInputs(point,terrain,point.authoredWorld.columns[3].xyz);
}
struct AiServerPlacedSpawnWorld::Impl {
    struct Vehicle {
        // Snapshot consumers do not construct simulation components. Physical runs use the
        // same graph, root and direct Armor in entry selection, AI and both world managers.
        struct Projection {
            VehicleCollisionGraph graph;
            VehicleRootPhysics body;
            std::map<size_t,ArmorState> armor;
            std::map<size_t,VehicleSeatCamera> cameraStates;
            Projection(const VehicleModel& model,const std::map<std::string,Mesh>& meshes):graph(model,meshes){
                body.linear.position=graph.nodes.front()->object.worldPosition();
                for(size_t i=0;i<model.nodes.size();++i){
                    auto p=ArmorParameters::fromNode(model.nodes[i]);
                    if(p.enabled)armor.emplace(i,ArmorState(p));
                    if(model.nodes[i].type=="camera")cameraStates.try_emplace(i,model.nodes[i]);
                }
            }
        };
        std::unique_ptr<Projection> snapshot;
        std::unique_ptr<VehicleDynamics> owned;
        VehicleDynamics* physical;
        VehicleCollisionGraph& graph;
        std::map<size_t,ArmorState>& armor;
        VehicleRootPhysics& body;
        struct Control {
            SoldierPlayerOwner* player=nullptr;ObjectNode* previous=nullptr;bool occupied=false;
            int lastPlayerId=-1;double lastExitTime=0;
            int id=-1,activeCameraIndex=0; // PCO+140, initialized at 0x1538d4.
            std::list<ObjectNode*> cameras;PlayerControlBinding binding;
        };
        std::map<size_t,Control> controls;
        std::map<size_t,VehicleSeatCamera>& cameraStates;
        std::vector<VehiclePosition> positions;
        AiRealPositions* aiPositions=nullptr;
        AiRealPositions::SideOwner realSides;
        std::function<bool(ObjectNode&,int)> canPublishLocalTeam;
        int reportedDeferredSide=0;
        std::map<size_t,std::unique_ptr<PlayerControlNetworkable>> networks;
        std::unique_ptr<SimpleObjectNetworkable> rootNetwork;
        bool rootNetworkInitialized=false;
        int rootTeam;uint32_t teamWrites=0;
        GridObject grid;
        QuadSphereGrid::Handle entryHandle=nullptr;
        bool published=false;
        Vehicle(const VehicleModel& model,const std::map<std::string,Mesh>& meshes,const Terrain& terrain,const ContactMaterials* materials,VehicleDynamics* existing)
            :snapshot(materials||existing?nullptr:std::make_unique<Projection>(model,meshes)),
             owned(materials?createPhysics(model,meshes,terrain,*materials):nullptr),
             physical(existing?existing:owned.get()),
             graph(physical?physical->graph:snapshot->graph),armor(physical?physical->armor:snapshot->armor),
             body(physical?physical->body:snapshot->body),
             cameraStates(physical?physical->cameraStates:snapshot->cameraStates),
             rootTeam(model.spawnPlacement&&model.spawnPlacement->teamOnVehicle?int(model.team):0),
             grid{&graph.nodes[0]->object,[this]{return graph.nodes[0]->object.boundingRadius(graph.context);}}{
            demand(&graph.model==&model,"Hosted vehicle catalogue and actual root have different identities");
            if(model.spawnPlacement&&model.spawnPlacement->teamOnVehicle)++teamWrites;
            // BObject<IPlayerObject> starts at 0x02090400 even for non-entry children.
            for(auto& n:graph.nodes)n->object.flags|=0x400;
        }
        void releaseTeam(){
            const auto& root=graph.model.nodes.front();
            demand(teamWrites,"Vehicle team reference underflow");
            if(--teamWrites==0){
                const bool retain=(root.properties.count("dontclearteamonexit")&&root.scalar("dontclearteamonexit")!=0)||
                    (root.properties.count("setdontclearteamonexit")&&root.scalar("setdontclearteamonexit")!=0);
                if(!retain)rootTeam=0;
            }
        }
        static std::unique_ptr<VehicleDynamics> createPhysics(const VehicleModel& model,
            const std::map<std::string,Mesh>& meshes,const Terrain& terrain,const ContactMaterials& materials){
            if(WillyGroundPhysics::hasCarEngine(model))return std::make_unique<WillyGroundPhysics>(model,meshes,terrain,materials);
            auto body=std::make_unique<PassiveVehiclePhysics>(model,meshes,terrain,materials);
            body->criticalDamage=[p=body.get()](size_t i){p->criticalMessage(i);};
            return body;
        }
        const VehiclePosition* positionFor(size_t owner){
            if(positions.empty())positions=vehiclePositions(graph);
            const auto found=std::find_if(positions.begin(),positions.end(),[&](const auto& p){return p.owner==owner;});
            return found==positions.end()?nullptr:&*found;
        }
        void attachSoldier(SoldierPlayerOwner& owner,const VehiclePosition& position,bool fake=false){
            auto& control=controls.at(position.owner);
            demand(fake||(!control.occupied&&!control.player),"Vehicle entry requires an unoccupied PCO");
            auto* soldier=owner.soldier();
            demand(soldier&&owner.controlledObject()==&soldier->state().object,"Vehicle entry needs the controlled soldier");
            control.player=&owner;control.previous=owner.controlledObject();
            const auto& node=graph.model.nodes.at(position.owner);
            if(node.properties.count("speedonenter")&&node.scalar("speedonenter")>0){
                demand(position.owner==0,"Nested speedOnEnter requires the selected PCO physics component");
                body.linear.velocity=graph.nodes.front()->object.worldTransform().columns[2].xyz*node.scalar("speedonenter");
            }
            for(const auto* key:{"forwardmod","setforwardmod"})if(node.properties.count(key)&&node.scalar(key)>0){
                demand(position.owner==0,"ForwardMod requires its actual root physics");
                body.linear.velocity=graph.nodes.front()->object.worldTransform().columns[2].xyz*node.scalar(key);
            }
            soldier->attachVehicleSeat(graph.nodes.at(position.seat)->object,position.seatless);
            applySoldierSeatAnimation(*soldier,graph,position);
        }
        const ArmorState* directArmor(size_t i)const{
            auto found=armor.find(i);return found==armor.end()?nullptr:&found->second;
        }
        const ArmorState* ancestorArmor(size_t i)const{
            for(int n=int(i);n>=0;n=graph.model.nodes.at(n).parent)if(const auto* state=directArmor(n))return state;
            return nullptr;
        }
    };
    bool setControlled(Vehicle&,PlayerConstruction&,ObjectNode&,int id,const PlayerControlServices&);
    const std::map<std::string,Mesh>& meshes;
    const Terrain& terrain;
    JeepLiveWorld* localWorld;
    AiLiveInformationWorld* localSoldiers=nullptr;
    std::vector<std::unique_ptr<Vehicle>> vehicles;
    std::unordered_map<const ObjectNode*,std::pair<Vehicle*,size_t>> entries;
    QuadSphereGrid grid;
    CollisionTraversalContext traversal;
    std::vector<VehicleDynamics*> bodies;
    std::map<const VehicleCollisionGraph*,size_t> graphIndices;
    VehicleSpawnerHolds spawnerHolds;
    std::set<const VehicleSpawnerPlacement*> representedSpawners;
    size_t spawnerIndex(VehicleCollisionGraph& g)const{
        const auto i=graphIndices.at(&g);
        demand(vehicles[i]->physical!=nullptr,"Spawner holding requires a physical placed vehicle");
        const auto& p=g.model.spawnPlacement;
        if(p&&p->holdObject&&p->parent)demand(representedSpawners.count(p->parent.get()),
            "Held vehicle lacks the actual parent spawner generation");
        return i;
    }
    Impl(const VehicleModels& models,const Terrain& t,const ContactMaterials* materials,JeepLiveWorld* local=nullptr):meshes(models.meshes),terrain(t),localWorld(local),
        grid(V3{t.worldSize*.5f,0,t.worldSize*.5f},32,t.worldSize*2){
        if(local){
            demand(&models==&local->vehicleCatalog&&local->modelCount()==models.vehicles.size(),
                "Host vehicle list differs from the registered placements");
            for(size_t index=0;index<local->modelCount();++index)addHostedBody(index);
        }else for(const auto& model:models.vehicles)add(model,materials,nullptr);
        if(materials)spawnerHolds.bind(bodies);
    }
    Vehicle& addHostedBody(size_t index){
        auto& body=localWorld->dynamics(index);
        if(index<vehicles.size()){
            // Inventory retains the actual PCO. Its world entries were removed
            // on pickup, while its physical model and creation slot survived.
            auto& retained=*vehicles[index];
            demand(retained.physical==&body&&!body.removed(),"Hosted vehicle publication has a different or removed physical owner");
            publishEntry(retained);
            return retained;
        }
        demand(index==vehicles.size(),"Hosted new vehicle skipped a creation slot");
        // The factory may select numbered Bundle children into an instance-owned model.
        add(body.graph.model,nullptr,&body);
        return *vehicles.back();
    }
    void publishEntry(Vehicle& vehicle){
        demand(!vehicle.published,"Hosted vehicle already has active world entries");
        const auto& nodes=vehicle.graph.model.nodes;
        for(size_t i=0;i<nodes.size();++i)if(nodes[i].type=="entrypoint")
            entries.emplace(&vehicle.graph.nodes[i]->object,std::make_pair(&vehicle,i));
        vehicle.entryHandle=grid.create(vehicle.grid,vehicle.grid.owner->worldPosition(),vehicle.grid.radius());
        vehicle.published=true;
    }
    void add(const VehicleModel& model,const ContactMaterials* materials,VehicleDynamics* existing){
        auto vehicle=std::make_unique<Vehicle>(model,meshes,terrain,materials,existing);
        publishEntry(*vehicle);
        graphIndices.emplace(&vehicle->graph,vehicles.size());
        if(vehicle->physical){
            bodies.push_back(vehicle->physical);
            if(model.spawnPlacement)representedSpawners.insert(model.spawnPlacement.get());
        }
        vehicles.push_back(std::move(vehicle));
    }
    void nestedNetworks(Vehicle& vehicle,const ObjectFreeCameraNetworkServices& services);
    void rootNetwork(Vehicle& vehicle,const ObjectFreeCameraNetworkServices& services);
    struct Entry {Vehicle* vehicle;std::optional<size_t> entry;size_t owner;float distance;};
    bool enterFromSoldier(SoldierPlayerOwner&,double,const std::function<std::optional<Entry>()>&,const EnterControl&,bool forced=false);
    std::optional<Entry> nearest(V3 position,int team,bool presenceOnly){
        const auto candidates=originalFlag400SphereObjects(position,15.f,nullptr,grid,traversal);
        std::vector<Entry> nearest;
        for(auto* candidate:candidates){
            auto it=entries.find(candidate);if(it==entries.end())continue;
            const auto& [vehicle,node]=it->second;
            auto owner=vehicle->graph.modelIndex.controlOwner(node);if(!owner)continue;
            auto control=vehicle->controls.find(*owner);
            if(control!=vehicle->controls.end()&&control->second.occupied)continue;
            const auto* armor=vehicle->ancestorArmor(node);
            if(!armor||armor->destroyed)continue;
            const auto d=vehicleEntryDistance(position,candidate->worldPosition(),15.f,15.f);
            if(!d||(!nearest.empty()&&*d>nearest.front().distance))continue;
            if(!vehicleEntryTeamPermits(team,vehicle->rootTeam))continue;
            Entry next{vehicle,node,*owner,*d};
            if(presenceOnly)return next;
            if(!nearest.empty()&&*d<nearest.front().distance)nearest.clear();
            nearest.push_back(next);
        }
        // Only equal *final* distances can affect the return. getFlags is a
        // pure load, so discarded intermediate ties need no template binding.
        if(nearest.empty())return std::nullopt;
        auto winner=nearest.front();
        for(const auto& candidate:nearest){
            if(winner.vehicle==candidate.vehicle&&winner.owner==candidate.owner)continue;
            const auto& graph=winner.vehicle->graph;
            const auto* flags=graph.nodes[winner.owner]->object.objectTemplate;
            const auto& pco=graph.model.nodes[winner.owner];
            // BFfindEntryPoint tests bit 0 of the previous PCO template.
            // The vehicle projection retains the CON setter for this bit.
            const bool retain=flags&&flags->read?(flags->read()&1u)!=0:
                pco.properties.count("saveinseparatefile")&&pco.scalar("saveinseparatefile")!=0;
            if(!retain)winner=candidate;
        }
        return winner;
    }
};
AiServerPlacedSpawnWorld::AiServerPlacedSpawnWorld(const VehicleModels& vehicles,const Terrain& terrain)
    :impl_(std::make_unique<Impl>(vehicles,terrain,nullptr)){}
AiServerPlacedSpawnWorld::AiServerPlacedSpawnWorld(const VehicleModels& vehicles,const Terrain& terrain,const ContactMaterials& materials)
    :impl_(std::make_unique<Impl>(vehicles,terrain,&materials)){}
AiServerPlacedSpawnWorld::AiServerPlacedSpawnWorld(const VehicleModels& vehicles,const Terrain& terrain,JeepLiveWorld& local)
    :impl_(std::make_unique<Impl>(vehicles,terrain,nullptr,&local)){
    demand(!local.hostedPlacements,"Vehicle placements already bound to a listen server");
    local.hostedPlacements=this;
}
bool AiServerPlacedSpawnWorld::borrowsVehicleBodies()const{return impl_->localWorld!=nullptr;}
AiServerPlacedSpawnWorld::~AiServerPlacedSpawnWorld(){
    if(impl_->localWorld)impl_->localWorld->hostedPlacements=nullptr;
}
JeepLiveWorld* AiServerPlacedSpawnWorld::localWorld()const{return impl_->localWorld;}
bool AiServerPlacedSpawnWorld::seatOccupied(const VehicleCollisionGraph& graph,size_t owner)const{
    const auto& vehicle=*impl_->vehicles.at(impl_->graphIndices.at(&graph));
    const auto it=vehicle.controls.find(owner);
    return it!=vehicle.controls.end()&&it->second.occupied;
}
const SoldierPlayerOwner* AiServerPlacedSpawnWorld::mapVehicleOccupant(const VehicleDynamics& body) const{
    const auto index=impl_->graphIndices.find(&body.graph);
    if(index==impl_->graphIndices.end())return nullptr;
    const auto& controls=impl_->vehicles.at(index->second)->controls;
    // findPlayerControlObjects exposes seats in ascending PCO ID order. Map
    // paint retains the last occupied player. Empty stations never add a marker.
    for(auto i=body.controlObjectIds.rbegin();i!=body.controlObjectIds.rend();++i){
        const auto seat=controls.find(i->second);
        if(seat!=controls.end()&&seat->second.occupied&&seat->second.player)return seat->second.player;
    }
    return nullptr;
}
SoldierPlayerOwner* AiServerPlacedSpawnWorld::occupiedEntryCandidate(V3 position,float searchRadius)const{
    const auto candidates=originalFlag400SphereObjects(position,searchRadius,nullptr,impl_->grid,impl_->traversal);
    float nearest=0x1.fffffep+127f;SoldierPlayerOwner* result=nullptr;
    for(auto* candidate:candidates){
        const auto found=impl_->entries.find(candidate);if(found==impl_->entries.end())continue;
        const auto& [vehicle,index]=found->second;
        const auto owner=vehicle->graph.modelIndex.controlOwner(index);if(!owner)continue;
        const auto seat=vehicle->controls.find(*owner);
        if(seat==vehicle->controls.end()||!seat->second.occupied)continue;
        const auto* armor=vehicle->ancestorArmor(index);
        if(armor&&armor->destroyed)continue; // Unlike the empty branch, absence is permitted.
        const auto distance=vehicleOccupiedEntryDistance(position,candidate->worldPosition(),
            vehicle->graph.model.nodes[index].scalar("setentryradius"),searchRadius);
        if(distance&&*distance<nearest){nearest=*distance;result=seat->second.player;}
    }
    return result;
}
int AiServerPlacedSpawnWorld::rootTeam(const VehicleCollisionGraph& graph)const{
    return impl_->vehicles.at(impl_->graphIndices.at(&graph))->rootTeam;
}
int AiServerPlacedSpawnWorld::rootCollisionPlayer(const VehicleCollisionGraph& graph,double time)const{
    auto index=impl_->graphIndices.find(&graph);
    if(index==impl_->graphIndices.end())return -1;
    const auto& controls=impl_->vehicles.at(index->second)->controls;
    auto root=controls.find(0);
    if(root==controls.end())return -1;
    const auto& station=root->second;
    return collisionDriverAfterExit(station.player?station.player->player.id:-1,station.lastPlayerId,station.lastExitTime,time);
}
void AiServerPlacedSpawnWorld::bindLocalSoldierInformation(AiLiveInformationWorld* world){impl_->localSoldiers=world;}
void AiServerPlacedSpawnWorld::setLocalSeat(VehicleCollisionGraph& graph,size_t owner,bool occupied,bool fake){
    auto& vehicle=*impl_->vehicles.at(impl_->graphIndices.at(&graph));
    auto& control=vehicle.controls[owner];
    auto& local=*impl_->localWorld;
    auto* player=local.playerOwners_.find(local.player.id);
    demand(player&&!player->bot&&(control.occupied!=occupied||fake),"Conflicting listen-server seat transition");
    if(occupied){
        control.player=player;control.occupied=true;
        const int enteredSide=player->player.side();
        if(vehicle.aiPositions){
            auto* primary=vehicle.aiPositions->find(graph.nodes.front()->object);
            const auto ready=[&](const auto* p){
                return !vehicle.canPublishLocalTeam||vehicle.canPublishLocalTeam(p->object,enteredSide);
            };
            if(ready(primary)&&std::all_of(primary->secondaries.begin(),primary->secondaries.end(),ready)){
                vehicle.aiPositions->setSide(*primary,enteredSide,vehicle.realSides);
                vehicle.reportedDeferredSide=0;
            }else if(vehicle.reportedDeferredSide!=enteredSide){
                // setSide 0x65ed04 retains Real plugins and reassigns their handles.
                // Seat/team ownership remains available while this AI operation is pending.
                vehicle.reportedDeferredSide=enteredSide;
                std::cerr<<"Deferred AI team change on "<<graph.model.name<<" to team "<<enteredSide
                    <<". Existing Real vehicle knowledge requires handle migration.\n";
            }
        }
        if(graph.nodes[owner]->mobile&&vehicle.body.sleepiness<=0)
            vehicle.body.sleepiness=vehicle.physical->parameters.framesBeforeSleep;
    }else{
        demand(control.player==player,"Listen-server exit lost its occupant");
        control.occupied=fake;
        if(!fake){
            control.lastPlayerId=player->player.id;control.lastExitTime=local.collisionWorldTime();
            control.player=nullptr;
        }
        vehicle.releaseTeam();
    }
    if(auto* live=impl_->localSoldiers){
        auto* soldier=player->soldier();
        if(soldier&&live->attached(soldier->state().object)){
            if(occupied)live->removePrimaryFromGrid(soldier->state().object);
            else if(!soldier->seated())live->reinsertPrimaryInGrid(soldier->state().object);
        }
    }
    graph.assignControlledPhysics(owner,occupied);
    // PCO::enter 154e70..154ed8 publishes AI side, wakes physics and removes
    // the old soldier's grid before the root PCO team reference is incremented.
    if(occupied){vehicle.rootTeam=player->player.side();++vehicle.teamWrites;}
}
void AiServerPlacedSpawnWorld::Impl::nestedNetworks(Vehicle& vehicle,const ObjectFreeCameraNetworkServices& services){
    auto& graph=vehicle.graph;
    for(size_t i=1;i<graph.nodes.size();++i){
        const auto& source=graph.model.nodes.at(i);
        if(source.type!="playercontrolobject")continue;
        auto property=source.properties.find("setnetworkableinfo");
        if(property==source.properties.end())property=source.properties.find("networkableinfo");
        if(property==source.properties.end()||property->second.empty())continue;
        demand(!vehicle.networks.count(i),"Nested PCO network component already initialized");
        auto created=PlayerControlNetworkable::attach(graph.nodes[i]->object,property->second,services);
        vehicle.networks.emplace(i,std::move(created)); // An attempted factory may legitimately return null.
    }
}
void AiServerPlacedSpawnWorld::initializeNestedPcoNetworks(const ObjectFreeCameraNetworkServices& services){
    for(auto& vehicle:impl_->vehicles)impl_->nestedNetworks(*vehicle,services);
}
void AiServerPlacedSpawnWorld::Impl::rootNetwork(Vehicle& vehicle,const ObjectFreeCameraNetworkServices& services){
    auto& graph=vehicle.graph;auto& node=graph.nodes.front()->object;
    const auto& root=graph.model.nodes.front();
    if(root.type!="playercontrolobject"||node.parent)return;
    auto property=root.properties.find("setnetworkableinfo");
    if(property==root.properties.end())property=root.properties.find("networkableinfo");
    if(property==root.properties.end()||property->second.empty())return;
    demand(!vehicle.rootNetworkInitialized,"Root PCO network already initialized");
    vehicle.rootNetwork=SimpleObjectNetworkable::attachRootPco(node,property->second,services,
        graph.nodes.front()->mobile?&vehicle.body:nullptr,vehicle.directArmor(0));
    vehicle.rootNetworkInitialized=true;
}
void AiServerPlacedSpawnWorld::initializeRootPcoNetworks(const ObjectFreeCameraNetworkServices& services){
    for(auto& vehicle:impl_->vehicles)impl_->rootNetwork(*vehicle,services);
}
void AiServerPlacedSpawnWorld::addHostedVehicle(size_t index,const ObjectFreeCameraNetworkServices& services){
    auto& vehicle=impl_->addHostedBody(index);
    impl_->nestedNetworks(vehicle,services);
    impl_->rootNetwork(vehicle,services);
}
void AiServerPlacedSpawnWorld::removeHostedEntry(VehicleCollisionGraph& graph){
    auto& v=*impl_->vehicles.at(impl_->graphIndices.at(&graph));
    demand(v.published,"Hosted vehicle has no active world entries to remove");
    if(v.entryHandle)impl_->grid.destroy(v.entryHandle);
    v.entryHandle=nullptr;v.published=false;
    for(const auto& node:graph.nodes)impl_->entries.erase(&node->object);
    v.networks.clear();v.rootNetwork.reset();v.rootNetworkInitialized=false;
}
const SimpleObjectNetworkable* AiServerPlacedSpawnWorld::rootNetwork(ObjectNode& object)const{
    for(const auto& v:impl_->vehicles)if(&v->graph.nodes.front()->object==&object)return v->rootNetwork.get();
    return nullptr;
}
const PlayerControlNetworkable* AiServerPlacedSpawnWorld::nestedNetwork(ObjectNode& object)const{
    for(const auto& v:impl_->vehicles)if(auto i=v->graph.findIndex(object)){
        auto network=v->networks.find(*i);return network==v->networks.end()?nullptr:network->second.get();
    }
    return nullptr;
}
void AiServerPlacedSpawnWorld::bindRealPositions(AiRealPositions& positions,AiRealPositions::SideOwner realSides,
        std::function<bool(ObjectNode&,int)> canPublishLocalTeam){
    for(const auto& vehicle:impl_->vehicles)if(&vehicle->graph==&positions.graph()){
        demand(!vehicle->aiPositions&&positions.find(vehicle->graph.nodes.front()->object),"Missing or duplicate placed vehicle primary AI");
        vehicle->aiPositions=&positions;vehicle->realSides=std::move(realSides);
        vehicle->canPublishLocalTeam=std::move(canPublishLocalTeam);return;
    }
    demand(false,"Vehicle AI registration belongs to a different placement world");
}
void AiServerPlacedSpawnWorld::unbindRealPositions(AiRealPositions& positions){
    for(const auto& vehicle:impl_->vehicles)if(vehicle->aiPositions==&positions){
        vehicle->canPublishLocalTeam={};vehicle->realSides={};vehicle->aiPositions=nullptr;return;
    }
}
SpawnPointInputs AiServerPlacedSpawnWorld::inputs(const SoldierSpawnPoint& point,int groupTeam)const{
    SpawnPointInputs input;
    if(impl_->localWorld){
        input=impl_->localWorld->spawnInputs(point);
    }else if(point.vehicle>=0){
        const auto& vehicle=*impl_->vehicles.at(size_t(point.vehicle));
        const auto node=size_t(point.node);
        auto& spawn=*vehicle.graph.nodes.at(node);
        input=pointWorldInputs(point,impl_->terrain,spawn.object.worldPosition());
        input.active=spawn.spawnPointActive;
        const auto* armor=vehicle.ancestorArmor(node);
        input.ancestorArmorCritical=armor&&(armor->critical||armor->destroyed);
    }else{
        input=pointWorldInputs(point,impl_->terrain,point.authoredWorld.columns[3].xyz);
    }
    if(point.enterOnSpawn||point.aiEnterOnSpawn)
        input.queryEnterableVehicle=[this,position=input.worldPosition,groupTeam]{return bool(impl_->nearest(position,groupTeam,true));};
    return input;
}
M4 AiServerPlacedSpawnWorld::pointWorld(const SoldierSpawnPoint& point)const{
    if(impl_->localWorld)return impl_->localWorld->spawnWorld(point);
    if(point.vehicle<0)return point.authoredWorld;
    return impl_->vehicles.at(size_t(point.vehicle))->graph.nodes.at(size_t(point.node))->object.worldTransform();
}
V3 AiServerPlacedSpawnWorld::pointVelocity(const SoldierSpawnPoint& point,V3 position)const{
    demand(point.vehicle>=0,"Root tangent speed requires a mounted spawn point");
    auto id=impl_->localWorld?impl_->localWorld->vehicleForSpawnPoint(point).value():size_t(point.vehicle);
    const auto& vehicle=*impl_->vehicles.at(id);
    return rootTangentSpeed(position,vehicle.graph.nodes.front()->object.worldPosition(),
        vehicle.body.linear.velocity,vehicle.body.angular.velocity);
}
bool AiServerPlacedSpawnWorld::enterAtSpawn(SoldierPlayerOwner& owner,double worldTime,
        const EnterControl& enterControl,const AdmitSpawnStation& admit){
    return impl_->enterFromSoldier(owner,worldTime,[&]{
        auto nearest=impl_->nearest(owner.controlledObject()->worldPosition(),owner.player.side(),false);
        if(nearest&&admit&&!admit(owner,nearest->vehicle->graph.nodes[nearest->owner]->object))nearest.reset();
        return nearest;
    },enterControl,true);
}
const char* AiServerPlacedSpawnWorld::missingBotStationProvider(ObjectNode& candidate,int side) const{
    for(const auto& vehicle:impl_->vehicles){
        auto& graph=vehicle->graph;auto i=graph.findIndex(candidate);
        if(!i)continue;
        auto owner=graph.modelIndex.controlOwner(*i);
        if(!owner)return nullptr; // Normal validateBFEntryPoint will reject it.
        const auto* station=vehicle->positionFor(*owner);
        if(!station)return "Vehicle entry needs its station controls and camera";
        if(auto reason=missingServerStationUpdate(*this,graph,*station))return reason;
        if(!vehicle->aiPositions)return "Vehicle entry needs its registered AI hierarchy";
        const auto* primary=vehicle->aiPositions->find(graph.nodes.front()->object);
        if(!primary)return "Vehicle entry needs its root AI object";
        if(vehicle->canPublishLocalTeam){
            const auto canChange=[&](auto* p){return vehicle->canPublishLocalTeam(p->object,side);};
            if(!canChange(primary)||!std::all_of(primary->secondaries.begin(),primary->secondaries.end(),canChange))
                return "Vehicle entry needs migration of existing side-specific AI records";
        }
        const auto& node=graph.model.nodes.at(*owner);
        for(const auto key:{"destroyonexit","setdestroyonexit"})
            if(node.properties.count(key)&&node.scalar(key)!=0.f)return "Vehicle station needs its additional entry or exit services";
        // A missing networkable can still attach a retail PCO without notifying
        // the living bot's equipment owner. Do not enable that partial path.
        const auto it=vehicle->networks.find(*owner);
        if(*owner==0?!vehicle->rootNetwork:(it==vehicle->networks.end()||!it->second))
            return "Vehicle station needs its server network component";
        return nullptr;
    }
    return nullptr; // Missing targets are ordinary failed attempts.
}
bool AiServerPlacedSpawnWorld::enterRequested(SoldierPlayerOwner& owner,double worldTime,
        const std::function<ObjectNode*()>& requested,const EnterControl& enterControl){
    return impl_->enterFromSoldier(owner,worldTime,[&]() -> std::optional<Impl::Entry>{
        auto* object=requested();
        if(!object)return {};
        for(auto& vehicle:impl_->vehicles){
            auto& graph=vehicle->graph;
            const auto index=graph.findIndex(*object);if(!index)continue;
            // validateBFEntryPoint uses the requested object's world position,
            // ancestor Armor, actual crew and an inclusive 15 m radius. It
            // looks up an EntryPoint, but does not measure from that child.
            VehicleEntryCalls calls;
            calls.occupied=[&](size_t station){return seatOccupied(graph,station);};
            calls.armorDestroyed=[&](size_t node)->std::optional<bool>{
                if(auto* armor=vehicle->directArmor(node))return armor->destroyed;
                return {};
            };
            const auto selected=validateVehicleEntry(graph,*index,owner.controlledObject()->worldPosition(),15.f,false,calls);
            if(!selected)return {};
            return Impl::Entry{vehicle.get(),std::nullopt,*selected,0};
        }
        return {};
    },enterControl);
}
bool AiServerPlacedSpawnWorld::Impl::enterFromSoldier(SoldierPlayerOwner& owner,double worldTime,
        const std::function<std::optional<Entry>()>& select,const EnterControl& enterControl,bool forced){
    if(!originalServerVehicleToggleReady(worldTime,owner.player.lastVehicleToggle))return false;
    auto* soldier=owner.soldier();
    demand(owner.bot&&(owner.player.alive||forced)&&soldier&&!soldier->dead()&&owner.controlledObject()==&soldier->state().object,
        "Bot vehicle entry requires the actual default soldier under BFPlayer control");
    if(owner.hand.recoil.remaining)return false;
    auto* item=owner.hand.inventory?owner.hand.inventory->selectedItem():nullptr;
    if(item&&!item->canChange(0))return false;
    auto selected=select();
    if(!selected)return false;
    auto& vehicle=*selected->vehicle;auto& graph=vehicle.graph;
    if(!vehicleEntryTeamPermits(owner.player.side(),vehicle.rootTeam))return false;
    const auto* found=vehicle.positionFor(selected->owner);
    demand(found,"Entry PCO has no original camera/seat definition");
    const auto& positions=vehicle.positions;
    for(const auto& position:positions){
        auto& control=vehicle.controls[position.owner];control.id=position.id;control.cameras.clear();
        for(auto i:position.cameras)control.cameras.push_back(&graph.nodes.at(i)->object);
        control.binding.cameras=[&control]()->const auto&{return control.cameras;};
    }
    AiServerSpawnSeat seat{graph,*found,selected->entry};
    auto& control=vehicle.controls.at(selected->owner);
    demand(bool(enterControl),"Vehicle entry requires canonical BFPlayer control and server entry services");
    vehicle.attachSoldier(owner,seat.position);
    const bool serverResult=enterControl(owner,seat);
    if(owner.controlledObject()==&seat.controlled())control.occupied=true;
    else control.player=nullptr;
    if(serverResult)owner.player.lastVehicleToggle=float(worldTime);
    return serverResult;
}
bool AiServerPlacedSpawnWorld::Impl::setControlled(Vehicle& vehicle,PlayerConstruction& player,ObjectNode& destination,
        int id,const PlayerControlServices& nonVehicle){
    auto& graph=vehicle.graph;
    PlayerControlServices calls;
    calls.queryObject=[&](ObjectNode& node){
        if(graph.findIndex(node))return &node;
        demand(bool(nonVehicle.queryObject),"Missing actual nonvehicle IObject");return nonVehicle.queryObject(node);
    };
    calls.queryControl=[&](ObjectNode& node)->PlayerControlBinding*{
        auto index=graph.findIndex(node);
        if(!index){demand(bool(nonVehicle.queryControl),"Missing actual nonvehicle PCO query");return nonVehicle.queryControl(node);}
        const auto it=vehicle.controls.find(*index);
        return it==vehicle.controls.end()?nullptr:&it->second.binding;
    };
    calls.child=[&](ObjectNode& node){
        if(graph.findIndex(node))return node.child(graph.context);
        demand(bool(nonVehicle.child),"Missing actual nonvehicle child query");return nonVehicle.child(node);
    };
    calls.templateClass=[&](ObjectNode& node)->uint32_t{
        auto index=graph.findIndex(node);
        if(!index){demand(bool(nonVehicle.templateClass),"Missing actual nonvehicle template class");return nonVehicle.templateClass(node);}
        if(!node.templateClass)throw std::runtime_error("Unknown controlled vehicle child template: "+graph.model.nodes.at(*index).type);
        return node.templateClass;
    };
    calls.handleMessage=[&](ObjectNode& node,int message,PlayerConstruction& recipient){
        auto index=graph.findIndex(node);
        if(!index){demand(bool(nonVehicle.handleMessage),"Missing actual nonvehicle message handler");nonVehicle.handleMessage(node,message,recipient);return;}
        demand(message>=2&&message<=5,"Unrecovered vehicle control message");
        const auto& source=graph.model.nodes.at(*index);
        if(source.type=="playercontrolobject"){
            if(vehicle.controls.at(*index).id!=recipient.identity().inputId())return;
        }else if(source.type=="camera"){
            demand(recipient.isAi(),"Placed passenger camera requires the actual human activation path");
            if(message==2||message==3)vehicle.cameraStates.at(*index).resetView();
        }else if(source.type=="firearms"){
            demand(localWorld,"FireArms control message needs its server weapon world");
            if(!localWorld->mountedWeaponForwardsControlMessage(graph,*index))return;
        }else if(source.type=="simpleobject"||source.type=="entrypoint"||source.type=="spawnpoint"){
            // SpawnPoint/BFSpawnPoint vtable+94 is the same SimpleObject
            // handler0x1955cc; control messages2..5 do not recurse.
            return; // SimpleObject::handleMessage handles 19, 20 and 21 only.
        }else if(source.type!="bundle"&&source.type!="seatobject"&&source.type!="animatedbundle"){
            if(handleVehicleEquipmentControlMessage(graph,vehicle.physical,*index,
                    message,[&](ObjectNode& child){calls.handleMessage(child,message,recipient);}))return;
            throw std::runtime_error("Placed vehicle child requires its original control message handler: "+source.name+" ("+source.type+")");
        }
        for(auto* child=node.child(graph.context);child;child=child->sibling)
            calls.handleMessage(*child,message,recipient);
    };
    calls.networkObject=[&](ObjectNode& node)->std::optional<PlayerNetworkObjectBinding>{
        auto index=graph.findIndex(node);
        if(!index){demand(bool(nonVehicle.networkObject),"Missing actual nonvehicle network owner");return nonVehicle.networkObject(node);}
        if(*index==0&&vehicle.rootNetworkInitialized){
            if(!vehicle.rootNetwork)return std::nullopt;
            return PlayerNetworkObjectBinding{&vehicle.rootNetwork->ownerPlayerId()};
        }
        auto initialized=vehicle.networks.find(*index);
        if(initialized!=vehicle.networks.end()){
            if(!initialized->second)return std::nullopt;
            return PlayerNetworkObjectBinding{&initialized->second->ownerPlayerId()};
        }
        const auto& source=graph.model.nodes.at(*index);
        auto info=source.properties.find("setnetworkableinfo");
        if(info==source.properties.end())info=source.properties.find("networkableinfo");
        if(info!=source.properties.end()&&!info->second.empty())
            throw std::runtime_error("Placed vehicle requires its declared network component: "+source.name+": "+info->second);
        return std::nullopt;
    };
    return PlayerControlTransitions::setVehicle(player,&destination,id,calls);
}
bool AiServerPlacedSpawnWorld::transferControl(PlayerConstruction& player,const AiServerSpawnSeat& seat,
    const PlayerControlServices& nonVehicle,AiLiveInformationWorld& live,const PlayerManager& players,
    const AiServerSeatTail* tail){
    auto& vehicle=*impl_->vehicles.at(impl_->graphIndices.at(&seat.graph));
    auto& graph=vehicle.graph;
    auto& control=vehicle.controls.at(seat.position.owner);
    demand(control.player&&control.player==player.nativeOwner()&&control.previous==player.controlState().controlled,
        "Vehicle control transfer lost the actual occupying BFPlayer or its previous object");
    if(!impl_->setControlled(vehicle,player,seat.controlled(),control.id,nonVehicle)){
        control.player=nullptr;return false;
    }
    control.occupied=true;
    if(tail&&tail->suspendHand&&control.player->soldier()&&control.previous==&control.player->soldier()->state().object)
        tail->suspendHand(*control.player);
    const auto& root=graph.model.nodes.front();
    if(root.properties.count("aitemplate")){
        if(!vehicle.aiPositions)throw std::runtime_error("Placed vehicle requires its root AI side transition: "+root.name);
        auto* primary=vehicle.aiPositions->find(graph.nodes.front()->object);
        demand(primary&&primary->isPrimary(),"Vehicle entry lost root AI primary identity");
        vehicle.aiPositions->setSide(*primary,control.player->player.side(),vehicle.realSides);
    }
    if(root.properties.count("aitemplate")&&graph.nodes.at(seat.position.owner)->mobile){
        demand(seat.position.owner==0&&vehicle.physical,"Mobile entry needs its actual dynamic root");
        if(vehicle.body.sleepiness<=0)vehicle.body.sleepiness=vehicle.physical->parameters.framesBeforeSleep;
    }
    demand(control.previous,"Vehicle entry lacks the previous controlled object");
    if(live.attached(*control.previous))live.removePrimaryFromGrid(*control.previous);
    vehicle.rootTeam=control.player->player.side();++vehicle.teamWrites; // Root PCO::setTeam, even on equal team.

    // PCO template+2a8 defaults to zero. A true setter requires the PCO's
    // collected SoldierSpawnPoint array and its live active bytes (+144).
    graph.setStationOccupied(seat.position.owner,true);
    forEachMountedWeapon(graph,seat.position.owner,[&](size_t node,const auto&){
        auto* gun=impl_->localWorld?impl_->localWorld->mountedFirearm(graph,node):nullptr;
        demand(gun,"Vehicle entry lost its registered firearm");
        gun->setFakeFire(false);
    });
    // Both on-foot toggles call enterVehicle with isDefault=false, isFake=false.
    // The old on-foot soldier remains BFPlayer's default vehicle.
    graph.assignControlledPhysics(seat.position.owner);
    demand(tail,"Vehicle entry requires the actual server clients and AI phase");
    if(tail->logEntry&&player.alive())tail->logEntry(player,seat);
    for(const auto* candidate:players.players())if(!candidate->isRemote())
        throw std::runtime_error("Vehicle entry with a local player requires its HUD root comparison");
    const auto* rootNet=vehicle.rootNetwork.get();
    const auto* nested=nestedNetwork(seat.controlled());
    if(seat.position.owner==0?!rootNet:!nested)return false;
    const auto networkId=seat.position.owner==0?rootNet->state().networkId:nested->state().networkId;
    tail->clients.publishVehicleEntry(uint8_t(player.identity().id()),networkId);
    demand(bool(tail->aiEnabled),"Vehicle entry requires GameServer's current AI gate");
    if(tail->aiEnabled()&&player.isAi()){
        demand(bool(tail->registeredBotPlayer),"Vehicle entry requires BotManager's actual player-ID lookup");
        auto* botPlayer=tail->registeredBotPlayer(player.identity().id());
        if(botPlayer){
            demand(botPlayer==player.nativeOwner(),"Vehicle change resolved a different bot");
            if(!botPlayer->aiLifecycle.inTransition&&!originalAiLiveBotIsDead(*botPlayer)){
                demand(bool(tail->changedVehicle),"Living vehicle change requires BotMain equipment refresh and plan invalidation");
                tail->changedVehicle(player,nullptr);
            }
        }
    }
    return true;
}
std::function<void()> AiServerPlacedSpawnWorld::prepareLivingExit(PlayerConstruction& player,AiServerOccupiedStation station,
        const M4& pose,const PlayerControlServices& controls,AiLiveInformationWorld& live,const PlayerManager& players,
        const AiServerSeatTail& tail,bool fake){
    auto* owner=player.nativeOwner();
    auto& graph=station.graph;
    auto& vehicle=*impl_->vehicles.at(impl_->graphIndices.at(&graph));
    auto& old=vehicle.controls.at(station.position.owner);
    demand(tail.worldTime&&tail.reenterSoldier&&tail.aiEnabled&&tail.registeredBotPlayer&&tail.changedVehicle,
        "Living server seat transfer requires active clock, soldier crew and AI equipment services");
    demand(!tail.logEntry,"Vehicle exit requires its paired game event logger");
    for(const auto* candidate:players.players())demand(candidate->isRemote(),"Local vehicle exit needs the HUD root comparison");
    auto& actor=*owner->soldier();
    auto& previousPCO=graph.nodes.at(station.position.owner)->object;
    demand(old.previous==&actor.state().object,"Vehicle exit requires the original soldier as previous PCO");
    const auto imported=vehicle.physical?vehicle.physical->eagleExitPose(station.position.owner):std::nullopt;
    return [&,owner,station,pose=imported.value_or(pose),fake]{
        graph.assignControlledPhysics(station.position.owner,false);
        demand(impl_->setControlled(vehicle,player,*old.previous,0,controls),"Failed to restore controlled soldier on exit");
        actor.detachVehicleSeat(pose,actor.state().physics.velocity);
        if(live.attached(actor.state().object))live.reinsertPrimaryInGrid(actor.state().object);
        vehicle.releaseTeam();
        old.lastPlayerId=player.identity().id();old.lastExitTime=tail.worldTime();
        tail.reenterSoldier(player);
        if(!fake)old.player=nullptr;
        actor.rememberVehicleExit(graph.nodes.front()->object,pose.columns[3].y);
        old.previous=nullptr;old.occupied=fake;
        actor.resetServerVehicleExitPhysics();
        if(vehicle.physical)vehicle.physical->resetSubmarineFloaters(station.position.owner);
        graph.setStationOccupied(station.position.owner,false);
        // DestroyOnExit is still inside PCO::exit, before the server publishes
        // its exit event. That event's byte is deadExit, not isFake.
        if(impl_->localWorld)impl_->localWorld->destroyOnVehicleExit(impl_->graphIndices.at(&graph),station.position.owner);
        tail.clients.publishVehicleExit(uint8_t(player.identity().id()),false);
        // GameServer's return-ID tail precedes its final AI equipment notice.
        if(!fake&&owner->player.returnVehicleId!=UINT32_MAX){
            demand(impl_->localWorld,"Guided return requires its live world");
            impl_->localWorld->returnGuidedControl(*owner);
        }
        if(tail.aiEnabled()){
            auto* bot=tail.registeredBotPlayer(player.identity().id());
            if(bot){
                demand(bot==owner,"Exit equipment notification resolved a different bot");
                // The old AI Physical is enabled before BotManager's transition/dead checks.
                tail.changedVehicle(player,live.attached(previousPCO)?&previousPCO:nullptr);
            }
        }
    };
}
void AiServerPlacedSpawnWorld::enterGuidedControl(PlayerConstruction& player,VehicleCollisionGraph& graph,bool fake,
        const PlayerControlServices& controls,AiLiveInformationWorld& live,const PlayerManager& players,const AiServerSeatTail& tail){
    auto& vehicle=*impl_->vehicles.at(impl_->graphIndices.at(&graph));
    const auto* found=vehicle.positionFor(0);demand(found,"Guided target has no root PCO camera/seat");
    for(const auto& position:vehicle.positions){
        auto& control=vehicle.controls[position.owner];control.id=position.id;control.cameras.clear();
        for(auto i:position.cameras)control.cameras.push_back(&graph.nodes.at(i)->object);
        control.binding.cameras=[&control]()->const auto&{return control.cameras;};
    }
    vehicle.attachSoldier(*player.nativeOwner(),*found,fake);
    transferControl(player,{graph,*found,std::nullopt},controls,live,players,&tail);
    demand(player.controlState().controlled==&graph.nodes.front()->object,"Guided PCO entry failed to transfer control");
}
void AiServerPlacedSpawnWorld::exitGuidedControl(PlayerConstruction& player,bool fake,const PlayerControlServices& controls,
        AiLiveInformationWorld& live,const PlayerManager& players,const AiServerSeatTail& tail){
    auto& owner=*player.nativeOwner();
    if(!player.alive()&&owner.player.returnVehicleId==UINT32_MAX){
        auto* previous=owner.controlledObject();
        demand(player.controlState().defaultCamera&&*player.controlState().defaultCamera,"Dead guided return lacks its real default camera");
        auto complete=releaseDeadStation(player,**player.controlState().defaultCamera,controls,tail.worldTime());
        if(complete)impl_->localWorld->deferObjectRemoval(reinterpret_cast<uintptr_t>(&owner.soldier()->state().object),std::move(complete));
        tail.clients.publishVehicleExit(uint8_t(player.identity().id()),true);
        if(tail.aiEnabled()&&tail.registeredBotPlayer(player.identity().id()))
            tail.changedVehicle(player,previous&&live.attached(*previous)?previous:nullptr);
        return;
    }
    auto station=occupiedStation(owner);const auto exit=VehicleExit::load(station.graph.model.nodes.at(station.position.owner));
    const auto pose=originalMatrixMultiply(placementTransform(exit.position,exit.rotation),station.graph.nodes.at(station.position.owner)->object.worldTransform());
    prepareLivingExit(player,station,pose,controls,live,players,tail,fake)();
}
std::function<void()> AiServerPlacedSpawnWorld::releaseDeadStation(PlayerConstruction& player,ObjectNode& camera,
        const PlayerControlServices& controls,double time){
    auto& owner=*player.nativeOwner();
    demand(!player.alive(),"Dead station release requires the cleared BFPlayer alive flag");
    if(owner.player.returnVehicleId!=UINT32_MAX){
        demand(impl_->localWorld,"Dead guided return requires its world");impl_->localWorld->exitGuidedControl(owner,false);
        return {};
    }
    auto station=occupiedStation(owner);
    auto& graph=station.graph;
    auto& vehicle=*impl_->vehicles.at(impl_->graphIndices.at(&graph));
    auto& old=vehicle.controls.at(station.position.owner);
    auto& actor=*owner.soldier();
    demand(old.previous==&actor.state().object,"Missing dead station's soldier");
    const bool destroy=station.position.seatless&&(actor.state().object.flags&1u);
    demand(impl_->setControlled(vehicle,player,camera,-1,controls),"Dead seat did not release BFPlayer control");
    graph.assignControlledPhysics(station.position.owner,false);
    old.lastPlayerId=owner.player.id;old.lastExitTime=time;old.player=nullptr;old.occupied=false;
    vehicle.releaseTeam();
    if(!destroy)return {}; // Exposed corpses stay attached.
    // GameServer::destroyObject calls exit(false) before setting the object's
    // disabled/destroyed state. This root has no SeatObject to perform the exit.
    const auto exit=VehicleExit::load(graph.model.nodes.at(station.position.owner));
    const auto pose=originalMatrixMultiply(placementTransform(exit.position,exit.rotation),
        graph.nodes.at(station.position.owner)->object.worldTransform());
    actor.detachVehicleSeat(pose,vehicle.body.linear.velocity);
    graph.setStationOccupied(station.position.owner,false);
    old.previous=nullptr;
    return actor.requestObjectDestruction();
}
void AiServerPlacedSpawnWorld::exitForReSpawn(PlayerConstruction& player,const PlayerControlServices& controls,
        AiLiveInformationWorld& live,const PlayerManager& players,const AiServerSeatTail& tail){
    auto* owner=player.nativeOwner();
    demand(owner&&player.isAi()&&player.alive(),"Server reSpawn exit requires a living bot");
    auto station=occupiedStation(*owner);auto& graph=station.graph;
    const auto exit=VehicleExit::load(graph.model.nodes.at(station.position.owner));
    const auto pose=originalMatrixMultiply(placementTransform(exit.position,exit.rotation),
        graph.nodes.at(station.position.owner)->object.worldTransform());
    // GameServer::reSpawnPlayer calls exitVehicle(false), without Use's
    // cooldown, obstruction test or post-exit velocity inheritance.
    prepareLivingExit(player,station,pose,controls,live,players,tail)();
}
std::function<void()> AiServerPlacedSpawnWorld::destroyExpiredSoldier(SoldierPreview& actor){
    demand(actor.dead()&&actor.removed(),"Hosted soldier destruction requires its expired lifetime");
    if(actor.state().object.destroyed)return {};
    if(actor.seated()){
        auto* parent=actor.state().object.parent;bool found=false;
        for(auto& vehicle:impl_->vehicles){
            const auto seat=vehicle->graph.findIndex(*parent);if(!seat)continue;
            const auto owner=vehicle->graph.modelIndex.controlOwner(*seat);
            demand(owner.has_value(),"Expired soldier attachment lacks its PCO");
            const auto* position=vehicle->positionFor(*owner);
            demand(position&&position->seat==*seat,"Expired soldier attachment differs from its registered seat");
            // GameServer0x3e5124 exits only the PCO still associated with this
            // soldier. A replaced corpse stays attached until immediateDestroy;
            // it must not receive a new occupant's seat-exit side effects.
            auto control=vehicle->controls.find(*owner);
            if(control!=vehicle->controls.end()&&control->second.previous==&actor.state().object){
                const auto exit=VehicleExit::load(vehicle->graph.model.nodes.at(*owner));
                const auto pose=originalMatrixMultiply(placementTransform(exit.position,exit.rotation),vehicle->graph.nodes.at(*owner)->object.worldTransform());
                actor.leaveVehicleSeat(pose,vehicle->body.linear.velocity);
                vehicle->graph.setStationOccupied(*owner,false);
                control->second.previous=nullptr;
            }
            found=true;break;
        }
        demand(found,"Expired soldier vehicle is absent from the placement world");
    }
    return actor.requestObjectDestruction();
}
bool AiServerPlacedSpawnWorld::toggleOccupiedSeat(PlayerConstruction& player,const PlayerControlServices& controls,
        AiLiveInformationWorld& live,const PlayerManager& players,const AiServerSeatTail& tail,
        const std::function<bool(V3,V3)>& blocked){
    auto* owner=player.nativeOwner();
    demand(owner&&player.isAi()&&player.alive()&&tail.worldTime,"Vehicle Use requires a living registered bot and clock");
    if(!originalServerVehicleToggleReady(tail.worldTime(),owner->player.lastVehicleToggle))return false;
    if(owner->player.returnVehicleId!=UINT32_MAX){
        exitGuidedControl(player,false,controls,live,players,tail);
        owner->player.lastVehicleToggle=float(tail.worldTime());return true;
    }
    auto station=occupiedStation(*owner);
    auto& graph=station.graph;
    auto& node=graph.nodes.at(station.position.owner)->object;
    const auto& vehicle=*impl_->vehicles.at(impl_->graphIndices.at(&graph));
    if(vehicle.physical&&!vehicle.physical->allowSubmarineExit(station.position.owner))return false;
    const auto exit=VehicleExit::load(graph.model.nodes.at(station.position.owner));
    const auto pose=exit.resolve(node.worldTransform(),blocked);
    if(!pose)return false;
    auto release=prepareLivingExit(player,station,*pose,controls,live,players,tail);
    release();
    owner->player.lastVehicleToggle=float(tail.worldTime());
    if(graph.nodes.front()->mobile)
        owner->soldier()->inheritVehicleExitVelocity(rootBody(graph).linear.velocity*exit.speedModifier);
    return true;
}
bool AiServerPlacedSpawnWorld::switchNumberedSeat(PlayerConstruction& player,const VehiclePosition& target,
        const PlayerControlServices& controls,AiLiveInformationWorld& live,const PlayerManager& players,
        const AiServerSeatTail& tail){
    auto* owner=player.nativeOwner();
    demand(owner&&player.isAi()&&player.alive(),"Numbered server seat transfer requires a live bot");
    auto station=occupiedStation(*owner);
    auto& graph=station.graph;
    auto& vehicle=*impl_->vehicles.at(impl_->graphIndices.at(&graph));
    const auto seat=std::find_if(vehicle.positions.begin(),vehicle.positions.end(),[&](const auto& p){return &p==&target;});
    demand(seat!=vehicle.positions.end(),"Numbered target is outside the occupied root's PCO list");
    auto& old=vehicle.controls.at(station.position.owner);
    auto& next=vehicle.controls.at(seat->owner);
    if(&old==&next||!station.position.permits(seat->id)||next.occupied)return false;
    demand(!next.player,"Unoccupied target seat retains a BFPlayer");
    const auto exit=VehicleExit::load(graph.model.nodes.at(station.position.owner));
    const auto pose=originalMatrixMultiply(placementTransform(exit.position,exit.rotation),graph.nodes.at(station.position.owner)->object.worldTransform());
    auto release=prepareLivingExit(player,station,pose,controls,live,players,tail);
    bool result=false;
    originalServerSwitchBotSeat(target,owner->player.lastVehicleToggle,release,[&](const VehiclePosition& position){
        vehicle.attachSoldier(*owner,position);
        result=transferControl(player,{graph,position,std::nullopt},controls,live,players,&tail);
    });
    return result;
}
ObjectWorldGridParameters AiServerPlacedSpawnWorld::gridParameters()const{
    const auto size=float(impl_->terrain.worldSize);
    return originalObjectWorldGridParameters(simd::float2{0,0},simd::float2{size,size});
}
VehicleRootPhysics& AiServerPlacedSpawnWorld::rootBody(VehicleCollisionGraph& graph){
    return impl_->vehicles.at(impl_->graphIndices.at(&graph))->body;
}
const ArmorState* AiServerPlacedSpawnWorld::directArmor(ObjectNode& object)const{
    for(const auto& vehicle:impl_->vehicles)if(auto i=vehicle->graph.findIndex(object)){
        return vehicle->directArmor(*i);
    }
    throw std::runtime_error("Vehicle armor query belongs to a different placement world");
}
bool AiServerPlacedSpawnWorld::pcoOccupied(ObjectNode& object)const{
    for(const auto& vehicle:impl_->vehicles)if(auto i=vehicle->graph.findIndex(object)){
        demand(vehicle->graph.model.nodes.at(*i).type=="playercontrolobject","Occupied flag requires a PCO");
        auto seat=vehicle->controls.find(*i);
        return seat!=vehicle->controls.end()&&seat->second.occupied;
    }
    throw std::runtime_error("Vehicle seat query belongs to a different placement world");
}
int AiServerPlacedSpawnWorld::pcoCameraIndex(const VehicleCollisionGraph& graph,size_t owner)const{
    const auto& vehicle=*impl_->vehicles.at(impl_->graphIndices.at(&graph));
    demand(graph.model.nodes.at(owner).type=="playercontrolobject","Active camera requires a PCO");
    const auto found=vehicle.controls.find(owner);
    // Control records are allocated on first entry. Before entry the PCO
    // retains the constructor's ordinal independently of its camera count.
    return found==vehicle.controls.end()?0:found->second.activeCameraIndex;
}
int AiServerPlacedSpawnWorld::pcoTeam(ObjectNode& object)const{
    for(const auto& vehicle:impl_->vehicles)if(auto i=vehicle->graph.findIndex(object)){
        demand(vehicle->graph.model.nodes.at(*i).type=="playercontrolobject","Team getter requires a PCO");
        // The admitted spawner and PCO::enter call setTeam on the root.
        return *i==0?vehicle->rootTeam:0;
    }
    throw std::runtime_error("Vehicle team query belongs to a different placement world");
}
SoldierPlayerOwner* AiServerPlacedSpawnWorld::occupyingPlayer(ObjectNode& object)const{
    for(const auto& vehicle:impl_->vehicles)if(auto i=vehicle->graph.findIndex(object)){
        auto seat=vehicle->controls.find(*i);
        if(seat==vehicle->controls.end()||!seat->second.occupied)return nullptr;
        return seat->second.player;
    }
    throw std::runtime_error("Vehicle seat query belongs to a different placement world");
}
AiServerOccupiedStation AiServerPlacedSpawnWorld::occupiedStation(SoldierPlayerOwner& player)const{
    auto* controlled=player.controlledObject();
    demand(controlled&&player.soldier(),"Passenger update requires a current player and vehicle");
    for(auto& vehicle:impl_->vehicles){
        auto index=vehicle->graph.findIndex(*controlled);
        if(!index)continue;
        const auto control=vehicle->controls.find(*index);
        demand(control!=vehicle->controls.end()&&control->second.occupied&&control->second.player==&player,
            "Passenger update requires the current PCO occupant");
        auto seat=std::find_if(vehicle->positions.begin(),vehicle->positions.end(),[&](const auto& p){return p.owner==*index;});
        demand(seat!=vehicle->positions.end()&&!seat->cameras.empty()&&
            player.soldier()->state().object.parent==&vehicle->graph.nodes.at(seat->seat)->object,
            "Passenger update requires its actual occupied attachment and selected camera");
        auto camera=vehicle->cameraStates.find(seat->camera);
        demand(camera!=vehicle->cameraStates.end(),"Passenger camera did not receive its entry reset");
        return {vehicle->graph,*seat,camera->second,vehicle->cameraStates,vehicle->positions};
    }
    throw std::runtime_error("Controlled passenger vehicle does not belong to this placement world");
}
VehicleDynamics* AiServerPlacedSpawnWorld::dynamics(const VehicleCollisionGraph& graph)const{
    return impl_->vehicles.at(impl_->graphIndices.at(&graph))->physical;
}
void AiServerPlacedSpawnWorld::visitDynamics(const std::function<void(VehicleDynamics&)>& visit)const{
    demand(impl_->bodies.size()==impl_->vehicles.size(),"Physical vehicle traversal requires the original contact materials");
    for(auto* body:impl_->bodies)visit(*body);
}
void AiServerPlacedSpawnWorld::refreshEntryCuller(VehicleCollisionGraph& graph){
    auto& vehicle=*impl_->vehicles.at(impl_->graphIndices.at(&graph));
    demand(vehicle.published,"Unpublished hosted vehicle in the entry culler");
    const auto position=vehicle.grid.owner->worldPosition();
    const auto radius=vehicle.grid.radius();
    // Quad insertion can decline a position. The original mover visit retries an
    // absent handle, including on the first movement after republication.
    if(!vehicle.entryHandle){
        vehicle.entryHandle=impl_->grid.create(vehicle.grid,position,radius);
        return;
    }
    const auto result=impl_->grid.update(vehicle.entryHandle,position,radius);
    if(!result.unchanged)vehicle.entryHandle=result.handle;
}
void AiServerPlacedSpawnWorld::dropSpawnedObject(VehicleCollisionGraph& graph){
    const auto i=impl_->spawnerIndex(graph);
    if(impl_->localWorld)impl_->localWorld->dropVehicleFromSpawner(i);
    else impl_->spawnerHolds.dropSpawnedObject(i);
}
bool AiServerPlacedSpawnWorld::spawnerHolding(VehicleCollisionGraph& graph)const{
    const auto i=impl_->spawnerIndex(graph);
    return impl_->localWorld?impl_->localWorld->modelHeldBySpawner(i):impl_->spawnerHolds.holding(i);
}
bool AiServerPlacedSpawnWorld::updateAdmittedSpawnerHold(VehicleCollisionGraph& graph){
    demand(!impl_->localWorld,"The listen server advances each hold in its own display frame");
    return impl_->spawnerHolds.frameSpawnedObject(impl_->bodies,impl_->spawnerIndex(graph));
}
void AiServerPlacedSpawnWorld::visitCollisionGraphs(const std::function<void(VehicleCollisionGraph&,const VehicleRootPhysics&)>& visit)const{
    for(const auto& vehicle:impl_->vehicles)visit(vehicle->graph,vehicle->body);
}
AiServerSpawnSelection::AiServerSpawnSelection(const SoldierSpawnCatalog& catalog,
    const std::vector<AiStrategicAreaRuntime*>& areas,const AiMainGlobals& main,
    const AiEnvironmentGlobals& environment,PointInputs points,std::function<float()> uniform)
    :catalog_(catalog),areas_(areas),main_(main),environment_(environment),
     pointInputs_(std::move(points)),uniform_(std::move(uniform)){}
const std::vector<int>& AiServerSpawnSelection::groups(int side){
    groupScratch_.clear();
    for(const auto& [id,group]:catalog_.groups)
        if(group.team==side&&!group.points.empty())groupScratch_.push_back(id);
    return groupScratch_;
}
bool AiServerSpawnSelection::active(int side,int id)const{
    if(id==0)return false;
    auto it=catalog_.groups.find(id);if(it==catalog_.groups.end())return false;
    const auto& group=it->second;const int team=group.team;
    // This adapter is the server branch of BFSpawnGroup::getActive(true).
    if(!group.active||group.disableBots)return false;
    for(auto index:group.points){
        const auto& point=catalog_.points.at(index);
        if(!point.active)continue;
        demand(bool(pointInputs_),"Missing live spawn point world state");
        if(originalSpawnPointActive(point,pointInputs_(point),true))return team==side&&!group.disableBots;
    }
    return false;
}
void AiServerSpawnSelection::markGroupPositionDirty(int group){groupPositions_.erase(group);}
AiSpawnWorldPosition AiServerSpawnSelection::position(int id){
    const auto& group=catalog_.groups.at(id);
    auto cached=groupPositions_.find(id);
    if(cached!=groupPositions_.end()&&cached->second.membershipRevision==group.membershipRevision)return cached->second.position;
    std::vector<SpawnMenuCentroidPoint> points;
    for(auto index:group.points){
        demand(bool(pointInputs_),"Missing spawn point position and ancestor armor");
        const auto point=pointInputs_(catalog_.points.at(index));
        points.push_back({point.worldPosition,point.ancestorArmorCritical});
    }
    const auto p=originalSpawnMenuCentroid(points);
    return groupPositions_.insert_or_assign(id,CachedPosition{group.membershipRevision,{p.x,p.y,p.z}}).first->second.position;
}
const AiSpawnStrategicObject* AiServerSpawnSelection::area(int id){
    if(id<0||size_t(id)>=areas_.size())return nullptr;
    auto* actual=areas_[size_t(id)];
    demand(actual&&actual->objectId==id,"Unexpected strategic manager entry in spawn lookup");
    auto [it,inserted]=areaViews_.try_emplace(actual);
    if(inserted){
        auto& view=it->second;
        view.position=[actual](int side){return actual->spatial.sidePosition[sideIndex(side)];};
        view.spawnValue=[actual](int side){return actual->sides[sideIndex(side)].temperature;};
        view.objectType=[]{return 0;}; // Actual AIStrategicArea::getType.
        view.knownEmptyVehicleCount=[this,actual](int side){
            auto* env=environment_.active;demand(env,"Missing BFEnvironment for area spawn query");
            auto& neutral=env->grids().grid(0,true);
            auto& team=env->grids().grid(side,true);
            std::vector<uint32_t> found;
            originalAiKnownEmptyVehicleQuery(neutral,team,actual->spatial.sidePosition[sideIndex(side)],
                actual->spatial.vehicleSearchRadius,found);
            demand(found.size()<=size_t(std::numeric_limits<int>::max()),"Original spawn count exceeds signed range");
            return int(found.size());
        };
    }
    return &it->second;
}
const AiSpawnStrategicObject* AiServerSpawnSelection::closest(AiSpawnWorldPosition position,int side){
    std::vector<AiStrategicGravityProvider> objects;objects.reserve(areas_.size());
    for(auto* actual:areas_){
        demand(actual&&actual->objectId,"Missing actual strategic object in manager inventory");
        objects.push_back({*actual->objectId,[actual](auto pos,int s){return originalAiStrategicAreaGravity(actual->spatial,pos,s);}});
    }
    auto id=originalAiClosestStrategicObject(objects,position,side);
    return id?area(*id):nullptr;
}
AiSpawnEnvironment AiServerSpawnSelection::environment(){
    AiSpawnEnvironment env;
    env.uniform=uniform_;
    env.spawnGroups=[this](int side)->const std::vector<int>&{return groups(side);};
    env.groupActive=[this](int side,int id){return active(side,id);};
    env.groupPosition=[this](int id){return position(id);};
    env.strategicObject=[this](int id){return area(id);};
    env.objectAtPosition=[this](auto pos,int side){return closest(pos,side);};
    env.captureReservations=[this](int side)->AiSpawnReservations*{
        demand(main_.main&&main_.main->owner,"Missing IAIMain for spawn reservations");
        auto* sai=main_.main->owner->strategicSide(unsigned(side));
        return sai?&sai->reservations():nullptr;
    };
    return env;
}
}
