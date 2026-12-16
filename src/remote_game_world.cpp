// SPDX-License-Identifier: GPL-3.0-or-later
#include "remote_game_world.hpp"
#include "network_baseline_layout.hpp"
#include "network_clock.hpp"
#include "remote_replay_infantry.hpp"
#include "online_movement_log.hpp"
#include "camera_vehicle_fov.hpp"
#include "network_read_error.hpp"
#include "gameplay_map.hpp"
#include "objective161.hpp"
#include "conquest_round.hpp"
#include "conquest_feedback.hpp"
#include "hosted_free_camera_world.hpp"
#include "scene.hpp"
#include "menu_font.hpp"
#include "player_nametags.hpp"
#include "hud_profile.hpp"
#include "supply_depot.hpp"
#include "object_firearm_life151.hpp"
#include "object_kit151.hpp"
#include "object_soldier151.hpp"
#include "object_initialization.hpp"
#include "remote_world_managers133.hpp"
#include "simple_object_networkable.hpp"
#include "remote_actor_world143.hpp"
#include "object_kit151.hpp"
#include "active_kit_part.hpp"
#include "remote_vehicle_prediction175.hpp"
#include "soldier_look.hpp"
#include "soldier_parachute.hpp"
#include "soldier_swim.hpp"
#include "skeletal_animation.hpp"
#include <cmath>
#include <deque>
#include <unordered_map>
#include <iostream>
#include "predicted_scales.hpp"
#include <utility>
namespace bf {
struct RemoteGameWorld::Impl {
    ObjectTemplateRegistry& templates;
    const PlayerConstruction* mapVehicleOccupant(const ObjectPcoConstruction143& root) const {
        for(auto i=root.pcos.rbegin();i!=root.pcos.rend();++i){
            const auto* station=actors->directPlayerControl(*i->second);
            if(station&&station->player)return static_cast<const PlayerConstruction*>(station->player);
        }
        return nullptr;
    }
    RemoteGameWorldSettings settings;
    // The reliable holder notification drives messages only. Late joiners
    // also receive the persistent state in BFPlayer::setNetUpdate, bit 2.
    int carriedFlagTeam(const PlayerConstruction& player)const{
        if(!settings.captureTheFlag||!player.alive()||!player.replicatedState().field14c)return 0;
        return player.team()==1?2:player.team()==2?1:0;
    }
    // At InitializeNetworkManager the join script has placed its scenery,
    // but StaticObjects.con and the remote database have not run yet. These
    // are existing level objects, outside both normal render traversals.
    std::vector<uint32_t> modeScenery;
    template<class Visit> void visitModeScenery(bool visibleOnly,Visit&& visit)const{
        for(const auto id:modeScenery){
            auto* node=settings.levelObjectIdentities->registeredObject(id);
            if(!node||node->destroyed||node->parent||(visibleOnly&&(node->flags&3)!=2))continue;
            auto* owner=settings.placedObjectOwner(*node);
            if(!owner||owner->released())continue;
            if(auto* mesh=owner->geometryInstance())visit(*node,*mesh);
        }
    }
    RemoteReplayInfantry replayBody;
    std::optional<net::ServerGameRulesEvent> cameraRules;
    struct ReceivedScout{ObjectNode* object;uint16_t networkId;float activated;};
    std::vector<ReceivedScout> scoutList;
    ArtillerySelection scoutSelection;
    std::function<void(ObjectNode&,uint16_t,bool)> scoutChange;
    uint64_t activeScout=0;
    int oldScoutMode=3;
    float oldScoutFov=0;
    float pendingCameraDelay=-1;
    M4 pendingCameraPose=matrix_identity_float4x4;
    std::vector<ObjectNode*> temporaryCameras;
    ObjectNode *engineHudStation=nullptr,*engineHudOwner=nullptr;
    PlayerNetworkMemoryState ownedMemorySettings;
    FreeCameraNetworkMemory ownedMemory{ownedMemorySettings};
    PlayerNetworkMemoryState& memorySettings;
    FreeCameraNetworkMemory& memory;
    HostedFreeCameraWorld cameraWorld;
    std::unique_ptr<RemoteActorWorld143> actors;
    RemoteVehiclePrediction175 vehicles;
    std::vector<RemoteFlightPose175> exitPath;
    ObjectNode* separatelySimulatedVehicle=nullptr;
    bool vehicleFovSet=false;
    AiPlayerNameIndex names{[](const std::string& a,const std::string& b){return strcasecmp(a.c_str(),b.c_str())==0;}};
    PlayerManager players;
    PlayerNetworkRegistration network;
    std::map<uint8_t,std::list<AiPlayerInput>> localInputLists;
    std::optional<uint8_t> localCreated;
    std::optional<int32_t> confirmedInput;
    std::optional<uint16_t> loggedControl;
    std::optional<uint32_t> firstInfantryLookInput;
    // Only the local prediction copy needs this. The server receives the
    // original axes and resolves its own item state. Corrections can span a
    // zoom toggle or inventory change, so retain the scale per numbered input.
    std::map<uint32_t,float> zoomedInputs;
    float lookScale(uint32_t sequence)const{
        const auto it=zoomedInputs.find(sequence);
        return it==zoomedInputs.end()?1.f:it->second;
    }
    void rememberZoom(const ObjectSoldierLife151& life,uint32_t sequence){
        // BFSoldier::handlePlayerInput 0xd7b74..0xd7b9c reads isZoomed
        // (saved FOV >= 0) and the template FOV, before render interpolation.
        auto* item=life.field3c8<life.inventory.size()?life.inventory[life.field3c8]:nullptr;
        auto* held=item?actors->owner(*item):nullptr;
        auto* gun=held?held->firearm():nullptr;
        if(!gun||!gun->predicted)return;
        const auto& zoom=gun->predicted->zoom();
        if(zoom.savedFieldOfView()>=0&&!zoom.parameters().eagleSniper)
            zoomedInputs.emplace(sequence,zoom.parameters().fieldOfView);
    }
    struct GroundSample {
        simd::float4x4 pose;
        PositionalPhysics physics;
        SoldierResponse contacts;
        SoldierSupport support;
        int sleepiness;
        uint16_t motion;
        SoldierStanceBlend stance;
        float pitch,yaw,underwater;
        bool terrainIntersection;
        std::shared_ptr<const RemoteLadderHistory178> ladder;
        std::array<int,2> bodyStates;
        std::vector<std::pair<ObjectNode*,ActiveKitState>> wornParts;
    };
    std::deque<std::pair<uint32_t,GroundSample>> groundSamples;
    std::optional<uint32_t> lastGroundInput;
    std::optional<uint32_t> pendingCanopy;
    void predictCanopy(ObjectSimpleOwner136& actor,const AiPlayerInput& input,uint32_t sequence){
        // GameServer 3f6cc0 sends message 18 before movement. The soldier
        // must already be falling (da374), not first start falling this tick.
        if(!input.test(22)||!firstInfantryLookInput||int32_t(sequence-*firstInfantryLookInput)<0)return;
        auto& life=*actor.soldier();
        if(life.parachute&&!(life.stateBits&0x10)&&life.stateMachines[0]&&
            soldierDeploysParachute(true,life.dead,life.stateMachines[0]->name()=="Lb_ParachuteFall")){
            actor.setSoldierParachuting(true);
            pendingCanopy=sequence;
        }
    }
    void reconcileCanopy(ObjectSimpleOwner136& actor,uint32_t confirmed){
        if(!pendingCanopy||int32_t(confirmed-*pendingCanopy)<0)return;
        pendingCanopy.reset();
        auto& life=*actor.soldier();
        auto* networked=actors->soldier(actor.object());
        // A sparse acknowledgement can omit unchanged (closed) state.
        // That baseline belongs to the server, not the predicted soldier.
        if(networked&&!networked->confirmedCanopy()&&(life.stateBits&0x10)){
            actor.setSoldierParachuting(false);
            if(!life.dead)actor.selectSoldierParachutePose("ParachuteFall");
        }
    }
    std::optional<SoldierNetworkable151::Landing> replayLanding;
    void recordGround(ObjectSimpleOwner136& actor,uint32_t sequence){
        auto* body=actor.dynamicPhysics();auto* response=actor.dynamicResponse();auto* life=actor.soldier();
        groundSamples.emplace_back(sequence,GroundSample{actor.object().worldTransform(),body->linear,response->contacts,
            life->groundSupport,body->sleepiness,life->motionBytes,life->stanceBlend,life->verticalLook,life->horizontalLook,body->underwater,response->intersectsTerrain,actors->captureLadder(actor),
            {life->stateMachines[0]?life->stateMachines[0]->current:-1,life->stateMachines[1]?life->stateMachines[1]->current:-1},{}});
        for(const auto& part:life->wornParts)if(auto* active=actors->owner(*part.object)->activeWornPart())
            groundSamples.back().second.wornParts.emplace_back(part.object,*active);
        groundSamples.back().second.support.flags=life->stateBits;
    }
    void restoreGround(ObjectSimpleOwner136& actor,const GroundSample& sample){
        auto* body=actor.dynamicPhysics();auto* response=actor.dynamicResponse();auto* life=actor.soldier();
        for(const auto& [object,saved]:sample.wornParts){
            const auto worn=std::find_if(life->wornParts.begin(),life->wornParts.end(),[target=object](const auto& part){return part.object==target;});
            if(worn!=life->wornParts.end())*actors->owner(*worn->object)->activeWornPart()=saved;
        }
        const auto& graph=actor.definition()->soldierSkeleton->animations;
        auto& lower=life->stateMachines[0];
        const int recorded=sample.bodyStates[0];
        // These states choose a different force law. Restoring a dry input
        // while keeping a later swim pose applies swim thrust a tick early.
        const auto usesSpecialMovement=[&](const AnimationState& state){
            return (state.flags&8)||(graph->vietnamSoldierPhysics&&(state.flags&0x180))||
                state.name=="Lb_EndSwim"||state.name.rfind("Lb_Parachute",0)==0;
        };
        const bool restoreMovementPose=lower&&lower->current>=0&&graph&&recorded>=0&&
            (usesSpecialMovement(graph->states.at(lower->current))||usesSpecialMovement(graph->states.at(recorded)));
        actor.setSoldierParachuting((sample.support.flags&0x10)!=0);
        if(restoreMovementPose)for(size_t i=0;i<sample.bodyStates.size();++i)
            if(life->stateMachines[i]&&sample.bodyStates[i]>=0)life->stateMachines[i]->setCurrent(sample.bodyStates[i]);
        actors->restoreLadder(actor,sample.ladder.get());
        actor.object().setRootAbsoluteTransformation(sample.pose);
        body->linear=sample.physics;body->underwater=sample.underwater;body->sleepiness=sample.sleepiness;response->contacts=sample.contacts;
        response->intersectsTerrain=sample.terrainIntersection;life->groundSupport=sample.support;
        constexpr uint16_t movementFlags=0x605f;
        life->stateBits=(life->stateBits&~movementFlags)|(sample.support.flags&movementFlags);
        life->motionBytes=sample.motion;life->stanceBlend=sample.stance;
        life->verticalLook=sample.pitch;life->horizontalLook=sample.yaw;
    }
    struct InfantryStep {
        ObjectNode* object;
        uint32_t sequence;
        AiPlayerInput input;
        RemoteActorWorld143::GroundInput before;
        std::array<float,3> scales;
    };
    std::optional<InfantryStep> pendingInfantry;
    PredictedScales predictedScales; // each input's live movement scales, reused by correction replay (0.19.1)
    void resetGround(bool releaseLadder=true){
        groundSamples.clear();lastGroundInput.reset();pendingInfantry.reset();predictedScales.clear();replayLanding.reset();
        if(releaseLadder){
            exitPath.clear();
            pendingCanopy.reset();
            zoomedInputs.clear();
            if(actors)actors->clearLocalLadder();
        }
    }
    bool simulationActive=false;
    std::optional<uint8_t> gameStatus;
    std::optional<uint32_t> simulationTick;
    const RemoteFlightPose175* exitPose(uint32_t frame)const{
        if(exitPath.empty())return nullptr;
        const auto index=frame-exitPath.front().frame;
        return index<exitPath.size()&&exitPath[index].frame==frame?&exitPath[index]:nullptr;
    }
    std::optional<net::PeerSnapshotClock> peerClock;
    uint32_t roundTimeLimit=0;
    double worldSeconds()const{return double(simulationTick.value_or(0))*(1.0/double(settings.simulationFps));}
    struct ControlBaseline {
        uint16_t networkId=0;
        // BaseLineData contains 512 halfwords. Only fields used as delta
        // references are retained at their original halfword offsets.
        using Entry=std::variant<net::SimpleObjectBaselineReferences140,net::SoldierBaseline150>;
        std::map<size_t,Entry> entries;
    };
    std::array<ControlBaseline,8> controlBaselines;
    bool receivedLevel=false;
    std::map<uint16_t,uint32_t> unresolvedObjects;
    std::map<uint16_t,uint8_t> unresolvedPlayers;
    std::optional<net::ServerDatabaseCompleteEvent> database;
    Impl(ObjectTemplateRegistry& t,NetworkableInfoManager& infos,RemoteGameWorldSettings s)
        :templates(t),settings(std::move(s)),
         memorySettings(settings.memorySettings?*settings.memorySettings:ownedMemorySettings),
         memory(settings.networkMemory?*settings.networkMemory:ownedMemory),cameraWorld(t,memory,infos,settings.bounds),
         players(names,{settings.playerClass,{&memorySettings}}){
        demand(settings.bounds.x>0&&settings.bounds.y>0&&std::isfinite(settings.simulationFps)&&settings.simulationFps>0,
            "Remote world requires actual level bounds and simulation rate");
        demand(bool(settings.memorySettings)==bool(settings.networkMemory),"Remote world requires matching actual memory settings and pools");
        cameraWorld.game.setIsAiLevel(settings.isAiLevel);
        cameraWorld.enableFreeCamera=settings.enableFreeCamera;
        if(settings.levelObjectIdentities&&settings.placedObjectOwner){
            for(const auto& [id,node]:settings.levelObjectIdentities->allRegisteredObjects()){
                if(node->parent||(node->templateClass!=0x947e&&node->templateClass!=0x94a2))continue;
                const auto* owner=settings.placedObjectOwner(*node);
                if(!owner||owner->released())continue;
                const auto* mesh=owner->geometryInstance();
                if(mesh&&mesh->declaration().geometryClass==SceneryGeometryClass::StandardMesh)
                    modeScenery.push_back(id);
            }
        }
    }
    PlayerNetworkGameBinding game(){return {[]{return true;},[]{return static_cast<PlayerNetworkServerClients*>(nullptr);}};}
    simd::float4x4 cameraRelative(PlayerConstruction& player,ObjectNode& camera,std::optional<uint32_t> beforeInput={})const {
        auto relative=camera.relativeTransform();
        auto* object=player.controlState().controlled;
        if(!object||camera.parent!=object||object->parent||!actors)return relative;
        auto* life=actors->soldierLife(*object);
        if(!life||!life->firstPerson)return relative;
        const auto& data=*actors->definitionFor(*object)->soldierSkeleton;
        SoldierLook look{life->verticalLook,life->horizontalLook};
        auto body=matrix_identity_float3x3;
        if(firstInfantryLookInput&&data.turnAngles&&data.pointAngles){
            const auto angles=*data.turnAngles,points=*data.pointAngles;
            const SoldierLookLimits limits{angles.x,angles.y,points.x,points.y};
            const float fps=settings.simulationFps,dt=1.f/fps;
            for(const auto& action:player.identity().actions().queuedActions()){
                if(!action.index||int32_t(*action.index-*firstInfantryLookInput)<0||
                    (beforeInput&&int32_t(*action.index-*beforeInput)>=0)||
                    (lastGroundInput&&int32_t(*action.index-*lastGroundInput)<=0)||
                    (confirmedInput&&int32_t(*action.index-uint32_t(*confirmedInput))<=0))continue;
                const auto input=originalServerActionInput(action.payload);
                const float forward=(life->stateBits&0x10)?0.f:input.get(3);
                const float strafe=(life->stateBits&0x10)?0.f:input.get(0);
                const float fire=input.get(8);
                AnimationInput animation;
                // The original correction replay (+5a9) bypasses ASM transitions
                // and their movement scales at d8250. Keep replay visual-only.
                const float scale=lookScale(*action.index);
                const float turn=look.beforeTransitions(sanitizeSoldierLookAxis(input.get(4))*scale,forward,strafe,fire,dt,fps,limits,animation);
                body=look.afterTransitions(body,turn,sanitizeSoldierLookAxis(input.get(5))*scale,forward,strafe,fire,dt,fps,limits);
            }
        }
        auto rotation=matrix_identity_float4x4;
        for(unsigned column=0;column<3;++column)rotation.columns[column].xyz=body.columns[column];
        return originalMatrixMultiply(look.cameraRelative(relative.columns[3].xyz),rotation);
    }
    std::optional<M4> infantryShotCamera(PlayerConstruction& player,std::optional<uint32_t> beforeInput={})const {
        auto* node=player.controlState().controlled;
        auto* camera=player.controlState().selectedCamera;
        if(!camera)return {};
        if(!node||camera->parent!=node||node->parent||!actors)return camera->worldTransform();
        const auto* life=actors->soldierLife(*node);
        if(!life)return camera->worldTransform();
        // FireArms::Fire reads the camera object's axes before the new numbered
        // action turns the soldier. The render camera additionally interpolates
        // and shakes, neither of which changes the firing direction.
        const auto relative=life->firstPerson?cameraRelative(player,*camera,beforeInput):
            SoldierLook{life->verticalLook,life->horizontalLook}.cameraRelative(camera->relativeTransform().columns[3].xyz);
        return originalMatrixMultiply(relative,node->worldTransform());
    }
    struct InfantryRenderBatch {
        ObjectNode* soldier;
        ObjectNode* camera;
        M4 root,relative;
    };
    std::unordered_map<ObjectNode*,M4> previousRoots,previousRotations;
    float previousFrameTime=0,endFrameTime=0;
    std::optional<InfantryRenderBatch> renderBatch;
    double renderTime=0;
    bool drawingInfantry(PlayerConstruction& p,ObjectNode& camera)const{
        auto* node=p.controlState().controlled;
        if(!p.alive()||!node||node->parent||camera.parent!=node||!actors)return false;
        const auto* life=actors->soldierLife(*node);
        const auto* station=actors->owner(camera);
        return life&&life->firstPerson&&station&&station->camera()&&station->camera()->viewMode==3;
    }
    M4 interpolate(const M4& previous,const M4& current)const{
        const auto start=previous.columns[3].xyz,delta=current.columns[3].xyz-start;
        if(start.y==474711.f||std::fabs(delta.y)>=4.f)return current;
        const float fraction=(std::min(float(renderTime),endFrameTime)-previousFrameTime)/(endFrameTime-previousFrameTime);
        auto result=skeletonQuaternionMatrix(skeletonSlerp(skeletonMatrixQuaternion(previous),skeletonMatrixQuaternion(current),fraction));
        result.columns[3].xyz=start+fraction*delta;
        return result;
    }
    std::optional<M4> interpolatedPart(ObjectNode& object,const std::optional<M4>& parent)const{
        if(!object.parent){
            if(object.templateClass==0x9495&&actors){
                if(auto* projectile=actors->projectile(object))if(auto position=projectile->displayPosition()){
                    auto pose=object.worldTransform();
                    pose.columns[3].xyz=*position;
                    return pose;
                }
            }
            const auto found=previousRoots.find(&object);
            if(vehicles.flight().retainedRoot()!=&object){
                if(found==previousRoots.end()||simd_equal(found->second,object.worldTransform()))return {};
                return interpolate(found->second,object.worldTransform());
            }
            const auto current=vehicles.displayRoot(object);
            if(found==previousRoots.end()||simd_equal(found->second,current)){
                if(!simd_equal(current,object.worldTransform()))return current;
                return {};
            }
            return interpolate(found->second,current);
        }
        if(object.flags&ObjectNode::absoluteMode)return {};
        const auto found=previousRotations.find(&object);
        const bool changed=found!=previousRotations.end()&&!simd_equal(found->second,object.relativeTransform());
        if(!parent&&!changed)return {};
        const auto relative=changed?interpolate(found->second,object.relativeTransform()):object.relativeTransform();
        return originalMatrixMultiply(relative,parent?*parent:object.parent->worldTransform());
    }
    std::optional<M4> interpolatedHierarchy(ObjectNode& object)const{
        if(!object.parent||(object.flags&ObjectNode::absoluteMode))return interpolatedPart(object,{});
        return interpolatedPart(object,interpolatedHierarchy(*object.parent));
    }
    // interpolatedHierarchy() kept in two parts: the drawn pose of the top of the chain (the root, or a
    // node placed absolutely) and the node's place in it, multiplied from the same relative poses.
    std::pair<M4,M4> displayAnchor(ObjectNode& object)const{
        M4 inTop=matrix_identity_float4x4;ObjectNode* at=&object;
        while(at->parent&&!(at->flags&ObjectNode::absoluteMode)){
            const auto found=previousRotations.find(at);
            const bool changed=found!=previousRotations.end()&&!simd_equal(found->second,at->relativeTransform());
            inTop=(changed?interpolate(found->second,at->relativeTransform()):at->relativeTransform())*inTop;
            at=at->parent;
        }
        const auto top=interpolatedPart(*at,{});
        return {top?*top:at->worldTransform(),inTop};
    }
    std::pair<M4,M4> infantryTransforms(PlayerConstruction& p,ObjectNode& camera,bool draw)const{
        auto* node=p.controlState().controlled;
        M4 root=node->worldTransform(),relative=cameraRelative(p,camera);
        if(draw&&renderBatch&&renderBatch->soldier==node&&renderBatch->camera==&camera&&drawingInfantry(p,camera)){
            root=interpolate(renderBatch->root,root);relative=interpolate(renderBatch->relative,relative);
        }
        return {root,relative};
    }
    ObjectFreeCameraOwner* camera(uint16_t id)const {
        const auto object=network.objects().find(id);if(object==network.objects().end())return nullptr;
        return freeCamera(*object->second);
    }
    void publishActor(ObjectNode& object,uint16_t id,const ObjectNetworkRegistrationServices& services){
        auto* simple=services.simpleComponent?services.simpleComponent(object):nullptr;
        auto* projectile=services.projectileComponent?services.projectileComponent(object):nullptr;
        auto* soldier=services.soldierComponent?services.soldierComponent(object):nullptr;
        auto* part=(object.templateClass==0x9496||object.templateClass==0x949a||object.templateClass==0x94a5||isObjectiveTemplate161(object.templateClass))&&services.vehiclePartComponent?services.vehiclePartComponent(object):nullptr;
        demand(!object.parent&&((simple&&simple->object()==&object&&simple->hasReceiveServices())||
            (soldier&&soldier->object()==&object)||(projectile&&projectile->object()==&object)||(part&&part->object()==&object)),"Remote actor lacks its initialized network receive owner");
        if(projectile)projectile->setCreateObjectFlag(0);else if(soldier)soldier->setCreateObjectFlag(0);else if(part)part->setCreateObjectFlag(0);else simple->setCreateObjectFlag(0);
        network.addObject(object,id,game(),services);
        if(object.templateClass==0x9496&&part){
            // GameClient::createObject immediately calls Kit::addWeaponsToNetworkManager.
            // Each firearm receives the manager's next ID in direct child order.
            for(auto* child=services.child(object);child;child=child->sibling){
                if(child->templateClass!=0x9494&&child->templateClass!=0x9497)continue;
                if(auto* weapon=services.vehiclePartComponent(*child);weapon&&weapon->state().objectInterfacePublished)
                    network.addObject(*child,0,game(),services);
            }
        }
        if(projectile)projectile->setGhostActive(false);else if(soldier)soldier->setGhostActive(false);else if(part)part->setGhostActive(false);else simple->setGhostActive(false);
        object.updateFlags(1,0);unresolvedObjects.erase(id);
    }
    // Online CTF (0.20.0). A flag's Item state names its carrier (a player id,
    // -1 when free). The original adds a picked-up flag to the soldier's
    // inventory; here it stays a root object and follows its carrier, so no
    // soldier code meets a flag. A free flag stays where the server puts it.
    template<class Visit> void visitFlags(const Visit& visit)const{
        if(!actors)return;
        for(const auto& [id,node]:network.objects()){
            if(!node||node->templateClass!=0x949a||node->destroyed)continue;
            auto* holder=actors->owner(*node);auto* item=holder?holder->flagItem():nullptr;
            if(item)visit(*node,*item);
        }
    }
    void updateCarriedFlags(){
        visitFlags([&](ObjectNode& flag,const ObjectKitItem151& item){
            if(item.ownerId<0)return;
            auto* carrier=players.findId(item.ownerId);if(!carrier||!carrier->alive())return;
            auto* followed=carrier->controlState().controlled; // the soldier, or the vehicle they are in
            if(!followed||followed->destroyed)return;
            // Above and just behind the carrier's head (my placement; the original
            // attaches it through the soldier's inventory, which is not traced).
            auto pose=followed->worldTransform();
            pose.columns[3].xyz+=pose.columns[1].xyz*2.6f-pose.columns[2].xyz*.2f;
            flag.setRootAbsoluteTransformation(pose);
        });
    }
    void create(const net::ServerCreateObjectEvent& event){
        demand(event.networkId!=0,"Remote object requires a server-assigned nonzero network ID");
        // An occupied explicit ID goes through retail assignId. The incumbent
        // keeps its ID, ghost updates, and correction history.
        if(!network.descriptors().count(event.networkId)){
            for(auto& slot:controlBaselines)if(slot.networkId==event.networkId)slot={};
        }
        const auto definition=templates.find(event.templateId);
        if(!definition)throw std::runtime_error("Remote template ID is not present in the original ordered registry: "+std::to_string(event.templateId));
        if(definition->templateClass!=0x948b){
            if(!settings.makeActorWorld)throw std::runtime_error("Remote object class requires its registered native factory: "+definition->type);
            if(!actors){
                auto source=*cameraWorld.services().network;source.classInfo=settings.networkClass;
                source.removeRegisteredObject=[this](uint16_t id){
                    if(!network.descriptors().count(id))return;
                    const auto found=network.objects().find(id);
                    demand(actors&&found!=network.objects().end(),"Kit child network ID has no registered object");
                    network.removeClientObject(*found->second,actors->registration());
                };
                actors=settings.makeActorWorld(source);
                if(actors){
                    actors->personalCameraMessage=[this](ObjectNode& object,int id,PlayerConstruction& player){
                        auto* owner=freeCamera(object);
                        demand(owner,"Unregistered personal camera in station hierarchy");
                        owner->handleMessage(id,&player);
                    };
                    actors->bindPlacedCollisionOwner(settings.placedObjectOwner);
                    actors->vehicleSoldierImpact=settings.vehicleSoldierImpact;
                    actors->vehicleSoldierImpactRange=settings.vehicleSoldierImpactRange;
                    actors->localSonarListener=[this]{
                        auto* player=players.localHumanPlayer();
                        return player?player->controlState().controlled:nullptr;
                    };
                    actors->scoutMarker=scoutChange;
                }
            }
            demand(bool(actors),"Remote actor factory construction failed");
            auto& object=actors->create(event);publishActor(object,event.networkId,actors->registration());return;
        }
        // Original receive-event factory899c1c initializes both vectors to0
        // before deserialization; a missing transform leaves those zeros.
        const auto transform=event.transform.value_or(net::ServerCreateObjectEvent::Transform{});
        for(float value:transform.position)demand(std::isfinite(value),"Invalid remote creation position");
        for(float value:transform.rotation)demand(std::isfinite(value),"Invalid remote creation rotation");
        auto services=cameraWorld.services();services.aiMainPresent=settings.aiMainPresent;services.sound=settings.sound;
        services.network->classInfo=settings.networkClass;
        if(settings.sharedCameraServices){
            auto networkServices=*services.network;
            services=settings.sharedCameraServices(networkServices);
            demand(services.identities&&services.world&&services.responses&&services.game&&services.traversal,
                "Remote camera factory requires the retained level's actual construction managers");
            services.network=std::move(networkServices);
        }
        auto& owner=cameraWorld.allocate(definition,std::move(services));owner.construct();
        auto& object=owner.object();const simd::float3 position{transform.position[0],transform.position[1],transform.position[2]};
        const simd::float3 rotation{transform.rotation[0],transform.rotation[1],transform.rotation[2]};
        object.world.columns[3].xyz=position;object.updatePoseFlags(0x00500020);
        object.world=placementTransform(position,rotation);object.updatePoseFlags(0x00500020);
        // Client createObject repeats root setTransformation after constructing
        // the same local-axis yaw/pitch/roll matrix, even for a zero pose.
        object.world=placementTransform(position,rotation);object.updatePoseFlags(0x00500020);
        object.updateFlags(0x40000);owner.initialize();
        // FreeCamera's actual StaticPhysicsNode::reset and StaticResponse reset
        // are original empty methods (40268/40ec4); it has no children.
        auto* component=owner.networkable();
        if(!component){
            const auto& source=definition->source;
            const auto message="Cannot create remote camera "+definition->name+" (template "+
                std::to_string(event.templateId)+", network object "+std::to_string(event.networkId)+
                ", "+source.file+":"+std::to_string(source.line)+"). "+owner.networkableFailure()+
                (definition->networkableInfo.empty()?std::string():" ("+definition->networkableInfo+")");
            owner.destroyConstructed();cameraWorld.cameras.pop_back();
            throw std::runtime_error(message);
        }
        component->setCreateObjectFlag(0);
        network.addObject(object,event.networkId,game(),cameraWorld.networkServices());
        cameraWorld.activeObject=&object;
        component->setGhostActive(false);object.updateFlags(1,0);
        unresolvedObjects.erase(event.networkId);
    }
    ObjectFreeCameraOwner* freeCamera(ObjectNode& object)const{
        if(object.templateClass!=0x948b)return nullptr;
        for(const auto& camera:cameraWorld.cameras)if(camera->allocatedObject()==&object)return camera.get();
        return nullptr;
    }
    std::map<ObjectNode*,PlayerControlBinding> actorControls;
    struct StationOccupant {
        ObjectNode* previous; // PCO +0x130 retains the previous control, including a personal camera or null.
        bool attached;
        bool retainedBody=false;
    };
    std::map<ObjectNode*,StationOccupant> stationOccupants;
    PlayerControlServices controls(){
        auto free=cameraWorld.controls();
        PlayerControlServices result;
        result.queryObject=[](ObjectNode& object){return &object;};
        result.queryControl=[this,lookup=free.queryControl](ObjectNode& object)->PlayerControlBinding*{
            if(freeCamera(object))return lookup(object);
            auto* pco=actors?actors->directPlayerControl(object):nullptr;if(!pco)return nullptr;
            auto& binding=actorControls[&object];
            binding.cameras=[pco]() ->const std::list<ObjectNode*>& {return pco->cameras;};
            return &binding;
        };
        result.handleMessage=[this](ObjectNode& object,int id,PlayerConstruction& who){
            if(auto* camera=freeCamera(object))camera->handleMessage(id,&who);
            else actors->soldierControlMessage(object,id,who);
        };
        result.networkObject=[this](ObjectNode& object)->std::optional<PlayerNetworkObjectBinding>{
            if(auto* camera=freeCamera(object)){auto* c=camera->networkable();if(c)return PlayerNetworkObjectBinding{&c->ownerPlayerId()};}
            else if(actors){
                if(auto* c=actors->soldier(object))return PlayerNetworkObjectBinding{&c->ownerPlayerId()};
                if(auto* c=actors->component(object))return PlayerNetworkObjectBinding{&c->ownerPlayerId()};
                if(auto* c=actors->positionComponent(object))return PlayerNetworkObjectBinding{&c->ownerPlayerId()};
            }
            return {};
        };
        result.child=[this](ObjectNode& object){return freeCamera(object)?object.child(cameraWorld.traversal):actors->child(object);};
        result.templateClass=[](ObjectNode& object){return object.templateClass;};return result;
    }
    void enter(PlayerConstruction& player,uint16_t id,bool makeDefault){
        // GameClient::setVehicle returns after an absent ID or a failed lookup.
        // A failed CreateObject remains in unresolvedObjects for database readiness.
        const auto found=network.objects().find(id);
        if(!id||found==network.objects().end())return;
        auto* owner=camera(id);
        if(!owner&&actors&&actors->soldier(*found->second)){
            auto& object=*found->second;auto* control=actors->directPlayerControl(object);
            demand(control&&!control->cameras.empty(),"Remote soldier requires an authored control camera");
            control->player=&player;
            PlayerControlTransitions::setVehicle(player,&object,control->id,controls());
            actors->soldierEntry(object,player);
            if(makeDefault)PlayerControlTransitions::setDefaultVehicle(player,player.controlState().controlled);
            if(!player.isRemote()){
                renderBatch.reset();resetGround();vehicles.clear();firstInfantryLookInput=player.identity().actions().nextIndex();
                actors->separatePlayerPhysics(object,true);object.updateFlags(0,1);
                if(makeDefault)actors->soldierView(object,true);
            }
            return;
        }
        if(!owner){
            demand(actors&&(actors->component(*found->second)||actors->positionComponent(*found->second)),
                "Vehicle entry requires the registered object's control interface");
            size_t depth=0;
            for(auto* node=found->second;node;node=node->parent){
                demand(++depth<=4096,"Native guard: vehicle control parent cycle");
                if(auto* pco=actors->directPlayerControl(*node)){
                    if(pco->field118)return; // The network receive path passes force=false.
                    auto* occupant=player.controlState().controlled;
                    const float forward=actors->definitionFor(*node)->pco->forwardMod;
                    if(forward>0){
                        auto* part=actors->owner(*node);
                        auto velocity=node->root().worldTransform().columns[2].xyz*forward;
                        if(auto* dyn=part->dynamicPhysics())dyn->linear.velocity=velocity;
                        else if(auto* point=part->pointPhysics())point->linear.velocity=velocity;
                    }
                    // A child station already belongs to its vehicle's composite. Only
                    // separately owned roots can become new physical children on entry.
                    const bool attach=occupant&&!occupant->parent&&occupant!=&node->root();
                    if(attach)actors->mountStationObject(*node,*occupant);
                    stationOccupants[node]={occupant,attach};
                    pco->player=&player;
                    if(!player.isRemote()){
                        exitPath.clear();pendingCanopy.reset();vehicles.flight().resetPresentation();
                        actors->setStationOccupiedLod(*node,true);
                    }
                    actors->setStationSonar(*node,true);
                    PlayerControlTransitions::setVehicle(player,node,pco->id,controls());
                    pco->field118=true;
                    if(auto* root=actors->directPlayerControl(node->root()))root->setTeam(player.team());
                    if(makeDefault)PlayerControlTransitions::setDefaultVehicle(player,player.controlState().controlled);
                    if(!player.isRemote()){
                        actors->separatePlayerPhysics(*node,true);
                        found->second->updateFlags(0,1);
                    }
                    return;
                }
            }
            return; // GameClient::enterVehicle found no IPlayerControlObject in the ancestry.
        }
        owner->enter(&player,false,[&](PlayerConstruction& p,ObjectNode* o,int input){
            PlayerControlTransitions::setVehicle(p,o,input,controls());});
        if(makeDefault)PlayerControlTransitions::setDefaultVehicle(player,player.controlState().controlled);
        if(!player.isRemote()){
            // Original disablePhysics41838c: static-node disable is empty;
            // BObject::setUpdateFrequencyType7fc5f4 still writes its real field.
            owner->setUpdateFrequencyType(10);
            owner->object().updateFlags(0,1);
        }
    }
    void exitVehicle(PlayerConstruction& player,bool exitPlayer){
        auto* controlled=player.controlState().controlled;if(!controlled)return;
        if(auto* camera=freeCamera(*controlled)){
            if(!player.isRemote())camera->setUpdateFrequencyType(0);
            camera->exit(false,[this](PlayerConstruction& p,ObjectNode* o,int input){PlayerControlTransitions::setVehicle(p,o,input,controls());});
            return;
        }
        auto seated=stationOccupants.find(controlled);
        if(seated!=stationOccupants.end()){
            auto& station=*actors->directPlayerControl(*controlled);
            auto* previous=seated->second.previous;
            const bool soldier=previous&&actors->soldierLife(*previous);
            demand(station.player==&player,"Server vehicle exit refers to another occupant");
            if(!player.isRemote())actors->separatePlayerPhysics(*controlled,false);
            // exitPlayer is a separate virtual. A dead soldier stays attached to
            // the vehicle while control returns to the player's personal camera.
            if(exitPlayer){
                if(!player.isRemote()){
                    vehicles.flight().resetPresentation();
                    actors->setStationOccupiedLod(*controlled,false);
                }
                auto camera=player.controlState().defaultCamera;
                demand(camera.has_value(),"Vehicle occupant lacks its initialized default camera field");
                PlayerControlTransitions::setVehicle(player,*camera,-1,controls());
                if(soldier){
                    actors->directPlayerControl(*previous)->player=nullptr;
                    actors->soldierView(*previous,false);
                    previous->updateFrequencyType=0;
                }else if(seated->second.attached)actors->dismountStationObject(*controlled,*previous);
                if(!player.isRemote()&&*camera)freeCamera(**camera)->setUpdateFrequencyType(10);
            }else{
                if(seated->second.attached)actors->dismountStationObject(*controlled,*previous);
                // GameClient::exitVehicle saves the previous PCO pose after its ordinary exit.
                const auto& definition=*actors->definitionFor(*controlled)->pco;
                pendingCameraDelay=definition.cameraDelayTime;
                if(pendingCameraDelay>0){
                    pendingCameraPose=controlled->worldTransform();
                    pendingCameraPose.columns[3].xyz-=pendingCameraPose.columns[2].xyz*definition.cameraDelayDistance;
                }
                if(!player.isRemote())actors->setStationOccupiedLod(*controlled,false);
                actors->setStationSonar(*controlled,false);
                if(previous){
                    auto* control=freeCamera(*previous)?nullptr:actors->directPlayerControl(*previous);
                    if(control)control->player=&player;
                    PlayerControlTransitions::setVehicle(player,previous,control?control->id:0,controls());
                    if(soldier){
                        actors->soldierEntry(*previous,player);
                        if(!player.isRemote()){
                            renderBatch.reset();resetGround();
                            if(simulationTick&&seated->second.attached)
                                exitPath=vehicles.flight().exitPath(controlled->root(),*simulationTick);
                            vehicles.clear();firstInfantryLookInput=player.identity().actions().nextIndex();
                            actors->separatePlayerPhysics(*previous,true);
                            actors->owner(*previous)->resetPhysics();
                        }else if(auto* net=actors->soldier(*previous)){
                            if(seated->second.attached)net->beginRemoteDismount();
                            if(!net->state().field0c)previous->updateFlags(1,0);
                        }
                    }else if(!player.isRemote()&&freeCamera(*previous))freeCamera(*previous)->setUpdateFrequencyType(10);
                }
            }
            if(auto* root=actors->owner(controlled->root());root&&root->pco())
                root->pco()->clearTeam(root->definition()->pco->dontClearTeamOnExit);
            station.field118=false;station.player=nullptr;
            if(exitPlayer&&soldier)seated->second.retainedBody=true;
            else stationOccupants.erase(seated);
            return;
        }
        if(!actors||!actors->soldier(*controlled))return;
        auto* soldier=actors->owner(*controlled)->soldier();auto* control=actors->directPlayerControl(*controlled);
        if(!player.isRemote())actors->separatePlayerPhysics(*controlled,false);
        if(control->player){
            const auto defaultCamera=player.controlState().defaultCamera;
            demand(defaultCamera.has_value(),"Remote soldier exit requires its original default camera field");
            PlayerControlTransitions::setVehicle(player,*defaultCamera,-1,controls());
            control->player=nullptr;if(!exitPlayer)soldier->hasPlayerInput=false;
            actors->soldierView(*controlled,false);
        }
        if(auto* now=player.controlState().controlled){
            if(auto* camera=freeCamera(*now)){
                if(!player.isRemote())camera->setUpdateFrequencyType(10);
                else if(auto* net=camera->networkable();net&&!net->state().field0c)now->updateFlags(1,0);
            }
        }
    }
    void applyTemporaryCamera(uint16_t networkId){
        const float delay=std::exchange(pendingCameraDelay,-1.f);
        if(!(delay>0)||!actors)return;
        auto found=network.objects().find(networkId);
        if(found==network.objects().end())return;
        // A FreeCamera implements its own camera interface and only accepts mode zero.
        if(auto* camera=freeCamera(*found->second)){camera->setViewMode(17);return;}
        for(auto* part=found->second;part;part=part->parent){
            const auto* station=actors->directPlayerControl(*part);
            if(!station)continue;
            if(station->cameras.empty())return;
            auto* object=station->cameras.front();
            auto& camera=*actors->owner(*object)->camera();
            if(camera.temporaryTime==-1)camera.savedExternalTransform=camera.externalTransform;
            camera.externalTransform=pendingCameraPose;
            actors->stationViewMode(*object,17,false)();
            camera.temporaryTime=std::max(camera.temporaryTime,delay);
            if(std::find(temporaryCameras.begin(),temporaryCameras.end(),object)==temporaryCameras.end())
                temporaryCameras.push_back(object);
            return;
        }
    }
    void releaseObjectBindings(ObjectNode& object){
        if(!exitPath.empty()&&exitPath.front().root==&object)exitPath.clear();
        if(auto* p=players.localHumanPlayer();p&&p->controlState().controlled&&&p->controlState().controlled->root()==&object.root())vehicles.clear();
        previousRoots.erase(&object);
        auto beingRemoved=[&](const ObjectNode* node){
            for(;node;node=node->parent)if(node==&object)return true;
            return false;
        };
        if(beingRemoved(engineHudOwner)||beingRemoved(engineHudStation))engineHudOwner=engineHudStation=nullptr;
        temporaryCameras.erase(std::remove_if(temporaryCameras.begin(),temporaryCameras.end(),beingRemoved),temporaryCameras.end());
        for(auto it=previousRotations.begin();it!=previousRotations.end();){
            if(beingRemoved(it->first))it=previousRotations.erase(it);else ++it;
        }
        if(renderBatch&&(beingRemoved(renderBatch->soldier)||beingRemoved(renderBatch->camera)))renderBatch.reset();
        // GameClient::_destroyObject (40987c) exits the parent station for a
        // separately deleted passenger. A forced exit instead leaves the body
        // in the composite. Removing that vehicle must visit the body's PCO
        // too, before the next round derives its ID counter from survivors.
        for(auto it=stationOccupants.begin();it!=stationOccupants.end();){
            auto* station=it->first;
            const auto [occupant,attached,retainedBody]=it->second;
            ++it;
            if(occupant!=&object&&!beingRemoved(station))continue;
            auto* control=actors->directPlayerControl(*station);
            auto* player=static_cast<PlayerConstruction*>(control->player);
            if(player&&player->controlState().controlled==station)exitVehicle(*player,false);
            else{
                if(attached&&retainedBody&&occupant!=&object){
                    // Inventory belongs to a separately registered kit. Return
                    // those children before the vehicle recursively releases it.
                    actors->releaseDestroyedInventory(*occupant);
                    previousRoots.erase(occupant);
                }else if(attached)actors->dismountStationObject(*station,*occupant);
                actors->setStationSonar(*station,false);
                if(control->field118)if(auto* root=actors->owner(station->root());root&&root->pco())
                    root->pco()->clearTeam(root->definition()->pco->dontClearTeamOnExit);
                control->field118=false;control->player=nullptr;
                stationOccupants.erase(station);
            }
        }
        if(actors)actors->releaseDestroyedInventory(object);
        for(auto* player:players.players()){
            auto& state=player->controlState();
            if(beingRemoved(state.controlled))
                PlayerControlTransitions::setVehicle(*player,nullptr,-1,controls());
            else{
                if(beingRemoved(state.selectedCamera))state.selectedCamera=nullptr;
                state.networkObjects.remove_if(beingRemoved);
            }
            if(beingRemoved(player->identity().defaultVehicle()))
                PlayerControlTransitions::setDefaultVehicle(*player,nullptr);
            if(beingRemoved(state.defaultCamera.value_or(nullptr)))
                PlayerControlTransitions::setDefaultCamera(*player,nullptr,controls());
        }
        for(auto it=actorControls.begin();it!=actorControls.end();){
            if(beingRemoved(it->first))it=actorControls.erase(it);
            else ++it;
        }
        for(auto& baseline:controlBaselines){
            const auto entry=network.objects().find(baseline.networkId);
            if(entry!=network.objects().end()&&beingRemoved(entry->second))baseline={};
        }
    }
    uint32_t currentInputIndex=0;
    void replicatedWeaponFrame(bool ordinaryUpdate,float seconds){
        if(!actors)return;
        // GameClient's +0x150 tree is keyed by the announced player ID.
        for(const auto& [id,player]:players.playersById()){
            auto* node=player->controlState().controlled;
            if(!node)continue;
            auto* hand=actors->soldier(*node);
            if(ordinaryUpdate&&(!hand||(!player->isRemote()&&!player->isAi())))continue;
            const auto* station=hand?nullptr:actors->component(*node);
            const auto* nested=hand||station?nullptr:actors->positionComponent(*node);
            // simulateFrame uses the controlled object's own networkable +0xc.
            if(!(hand?hand->state().field0c:station?station->state().field0c:nested?nested->state().field0c:0))continue;
            const auto pose=hand?infantryShotCamera(*player):std::nullopt;
            if(ordinaryUpdate){
                actors->advanceInfantryWeapon(*node,currentInputIndex,pose?&*pose:nullptr,seconds,false);
                continue;
            }
            const auto state=player->replicatedState();
            AiPlayerInput input;
            input.enabled=(uint64_t(1)<<8)|(uint64_t(1)<<23);
            input.values[8]=float(state.primaryFireHeld);
            input.values[23]=float(state.alternateFireHeld);
            if(hand)actors->predictInfantryWeapon(*node,input,currentInputIndex,pose?&*pose:nullptr,nullptr,!player->isRemote()&&!player->isAi());
            else actors->predictStationWeapons(*node,input,currentInputIndex,true);
        }
    }
    void createPlayer(const net::ServerCreatePlayerEvent& event){
        demand(event.networkId!=0,"Remote player requires a server-assigned nonzero network ID");
        demand(!network.descriptors().count(event.networkId),"Duplicate remote player network ID");
        if(!event.remote){
            demand(!players.localHumanPlayer(),"Remote session already has a local player");
            demand(settings.localView&&settings.viewDistance&&settings.languageDirectoryUpdate,
                "Local remote player requires actual view, setup distance and language bindings");
        }
        // Verify required owners before irreversible publication. The original
        // logs missing camera IDs; native must not ACK unresolved construction.
        const auto defaultObject=network.objects().find(event.defaultVehicleId);
        const bool soldierDefault=defaultObject!=network.objects().end()&&actors&&actors->soldier(*defaultObject->second);
        bool defaultControl=camera(event.defaultVehicleId)||soldierDefault;
        if(!defaultControl&&defaultObject!=network.objects().end()&&actors)
            for(auto* node=defaultObject->second;node;node=node->parent)
                if(actors->owner(*node)&&actors->directPlayerControl(*node)){defaultControl=true;break;}
        demand(camera(event.defaultCameraId)&&defaultControl,
            "Remote player default camera/vehicle has not been constructed");
        auto* player=players.createPlayer(PlayerConstruction::classId,event.name,event.playerId);
        demand(player,"Unable to create server-announced player identity");
        if(!event.remote){
            player->setRenderView(settings.localView);settings.localView->setViewDistance(settings.viewDistance());
            player->respawnState().remaining=0;
            localInputLists.emplace(event.playerId,std::list<AiPlayerInput>{});
            player->setSpawnGroup(0);player->setIsRemote(false);players.setLocalHumanPlayer(player);
        }else{player->setIsRemote(true);player->setIsAi(event.isAI);}
        player->identity().setName(event.name,names);
        player->setTeam(event.team,[&]{return players.localHumanPlayer();},settings.languageDirectoryUpdate);
        player->setSpawnGroup(0); // Client ignores the transmitted spawn-group byte here.
        PlayerControlTransitions::setDefaultCamera(*player,&camera(event.defaultCameraId)->object(),cameraWorld.controls());
        enter(*player,event.defaultCameraId,true);enter(*player,event.defaultVehicleId,true);
        if(event.remote&&event.kitId&&soldierDefault){
            const auto kit=network.objects().find(event.kitId);
            if(kit!=network.objects().end()&&actors->definitionFor(*kit->second)&&actors->definitionFor(*kit->second)->kit){
                actors->pickupKit(*player->identity().defaultVehicle(),*kit->second);
                player->setKitNetworkId(event.kitId);
            }
        }
        network.addNetworkable(*player,event.networkId,game());
        unresolvedPlayers.erase(event.networkId);
        if(!event.remote)localCreated=event.playerId;
    }
    void destroyPlayer(uint8_t id){
        auto* player=players.findId(id);
        if(!player)return;
        if(settings.playerDisconnected)settings.playerDisconnected(player->identity().name());
        network.removeClientNetworkable(player->networkState().networkId);
        for(const auto& camera:cameraWorld.cameras)camera->forgetPlayer(*player);
        for(const auto& [object,binding]:actorControls){
            auto* pco=actors->directPlayerControl(*object);
            if(pco&&pco->player==player)pco->player=nullptr;
        }
        if(players.localHumanPlayer()==player){
            localCreated.reset();confirmedInput.reset();simulationActive=false;controlBaselines={};
        }
        players.destroyPlayer(*player);
        localInputLists.erase(id);
    }
    PlayerNetworkReceiveServices playerReceiveServices(){
        auto time=settings.worldTime;
        if(simulationTick)time=[this]{return worldSeconds();};
        return {[this]{return players.localHumanPlayer();},std::move(time),
            [this](ObjectNode& object,int mode,bool outside)->std::function<void()>{
                if(auto* camera=freeCamera(object))return [camera,mode,outside]{camera->setViewMode(mode,nullptr,outside);};
                if(!actors)return {};
                ObjectNode* rider=nullptr;
                for(auto* station=object.parent;station;station=station->parent){
                    if(!actors->directPlayerControl(*station))continue;
                    if(auto seat=stationOccupants.find(station);seat!=stationOccupants.end())rider=seat->second.previous;
                    break;
                }
                return actors->stationViewMode(object,mode,outside,rider);
            }};
    }
    void applyDescriptor(uint16_t id,const net::NetworkGhostPayload& payload,const std::array<float,3>& origin,float time,bool initial,
        const std::function<void()>& beforeApply={},const net::NetworkGhostControl* control=nullptr,
        std::optional<std::array<float,3>>* receivedVelocity=nullptr){
        const auto found=network.descriptors().find(id);
        demand(found!=network.descriptors().end(),"Remote control descriptor is not registered");
        const auto& groups=found->second->properties();
        ControlBaseline* slot=nullptr;
        const auto snapshotHalfwords=[](const NetworkableReference& reference)->size_t{
            if(reference.simpleObject())return 100;
            if(reference.soldier())return 72;
            if(reference.camera()||reference.position())return 0;
            if(auto* part=reference.vehiclePart()){
                if(const auto size=part->independentCorrectionHalfwords())return *size;
            }
            throw std::runtime_error("Remote control component needs its original baseline layout");
        };
        std::vector<size_t> groupOffsets; // the same places getBaseLine saves to, below
        if(control){
            demand(control->baselineIndex<controlBaselines.size(),"Invalid remote correction baseline index");
            slot=&controlBaselines[control->baselineIndex];
            std::vector<size_t> sizes;
            for(const auto& group:groups){
                demand(!group.empty(),"Empty original descriptor property group");
                for(const auto& reference:group)snapshotHalfwords(reference);
                sizes.push_back(snapshotHalfwords(group.front()));
            }
            groupOffsets=net::controlBaselineOffsets(sizes);
            demand(sizes.empty()||groupOffsets.back()+sizes.back()<=512,"Remote control descriptor exceeds the original baseline capacity");
        }
        size_t cursor=0; // the current group's baseline place
        const auto baseline=[&](auto type,size_t){
            using T=decltype(type);
            std::optional<T> result;
            if(control&&control->delta){
                demand(slot->networkId==id,"Remote correction needs a saved property baseline for this object");
                const auto entry=slot->entries.find(cursor);
                demand(entry!=slot->entries.end(),"Remote correction references an unavailable baseline at its original offset");
                const auto* saved=std::get_if<T>(&entry->second);
                demand(saved,"Remote correction component differs from the saved baseline class");result=*saved;
            }
            return result;
        };
        // Validate the exact complete component body before mutating its ring.
        auto validation=payload.reader();
        for(const auto& group:groups){
            demand(!group.empty(),"Empty original descriptor property group");
            if(control)cursor=groupOffsets[size_t(&group-groups.data())];
            auto groupStart=validation;
            for(const auto& reference:group)try{
                auto* rootVelocity=receivedVelocity && &reference==&groups.front().front()?receivedVelocity:nullptr;
                if(auto* player=reference.player()){
                    auto next=groupStart;player->validateNetworkUpdate(next,playerReceiveServices());validation=next;continue;
                }
                if(auto* manager=reference.manager()){
                    auto next=groupStart;manager->validateNetworkUpdate(next);validation=next;continue;
                }
                if(auto* simple=reference.simpleObject()){
                    auto next=groupStart;simple->validateNetworkUpdate(next,origin,time,initial,control!=nullptr,baseline(net::SimpleObjectBaselineReferences140{},100),rootVelocity);validation=next;continue;
                }
                if(auto* soldier=reference.soldier()){
                    auto next=groupStart;soldier->validate(next,origin,time,control!=nullptr,baseline(net::SoldierBaseline150{},72),rootVelocity);validation=next;continue;
                }
                if(auto* projectile=reference.projectile()){auto next=groupStart;projectile->validate(next,origin);validation=next;continue;}
                if(auto* part=reference.vehiclePart()){auto next=groupStart;part->validate(next);validation=next;continue;}
                if(reference.position()){validation=groupStart;continue;} // PCO setNetUpdate at 80d534 consumes zero bits.
                demand(reference.camera(),"Remote descriptor component has no receive implementation yet");
                auto* component=reference.camera();
                demand(component->object()&&!component->object()->parent,
                    "Remote FreeCamera transform requires its actual root owner");
                auto next=groupStart;const auto update=net::readNetworkFreeCameraUpdate(next,origin);
                if(update.position)for(float value:*update.position)demand(std::isfinite(value),"Invalid remote camera position");
                validation=next;
            }catch(const net::NetworkReadError& error){
                auto* object=reference.associatedObject();
                throw error.at(control?net::NetworkReadFault::Stage::ControlProperty:net::NetworkReadFault::Stage::GhostProperty,
                    id,int(&group-groups.data()),object?object->templateClass:0);
            }
        }
        demand(validation.remainingBits()==0,"Original ghost component length differs from descriptor consumption");
        if(beforeApply)beforeApply();
        auto bits=payload.reader();
        for(const auto& group:groups){
            if(control)cursor=groupOffsets[size_t(&group-groups.data())];
            auto groupStart=bits;
            for(const auto& reference:group){
                if(auto* player=reference.player()){
                    auto next=groupStart;player->receiveNetworkUpdate(next,time,initial,playerReceiveServices());bits=next;continue;
                }
                if(auto* manager=reference.manager()){
                    auto next=groupStart;manager->receiveNetworkUpdate(next,initial);bits=next;continue;
                }
                if(auto* simple=reference.simpleObject()){
                    auto next=groupStart;simple->receiveNetworkUpdate(next,origin,time,initial,control!=nullptr,baseline(net::SimpleObjectBaselineReferences140{},100));bits=next;continue;
                }
                if(auto* soldier=reference.soldier()){
                    auto next=groupStart;soldier->receive(next,origin,time,initial,control!=nullptr,baseline(net::SoldierBaseline150{},72),network.movingObjectFlag());bits=next;continue;
                }
                if(auto* projectile=reference.projectile()){auto next=groupStart;projectile->receive(next,origin,time,initial);bits=next;continue;}
                if(auto* part=reference.vehiclePart()){auto next=groupStart;part->receive(next,time,initial);bits=next;continue;}
                if(reference.position()){bits=groupStart;continue;}
                auto* component=reference.camera();auto* owner=camera(component->networkId());
                // Aliased group members may share the root ID, so normalize
                // through their actual object owner rather than a second ID map.
                if(!owner||owner->networkable()!=component)owner=&cameraWorld.owner(*component->object());
                auto next=groupStart;
                component->receiveNetworkUpdate(next,origin,time,initial,
                    [owner](int32_t v){owner->setNetworkField170(v);},
                    [&](bool v){cameraWorld.enableFreeCamera=uint8_t(v);});
                bits=next;
            }
        }
        if(control&&!control->delta){
            // getBaseLine takes only the first member of each property group.
            ControlBaseline saved;
            saved.networkId=id;
            for(const auto& group:groups){
                const auto& first=group.front();const auto offset=groupOffsets[size_t(&group-groups.data())];
                if(auto* simple=first.simpleObject())saved.entries.emplace(offset,simple->controlBaseline());
                if(auto* soldier=first.soldier())saved.entries.emplace(offset,soldier->controlBaseline());
            }
            *slot=std::move(saved);
        }
    }
};
RemoteGameWorld::RemoteGameWorld(ObjectTemplateRegistry& t,NetworkableInfoManager& i,RemoteGameWorldSettings s)
    :impl_(std::make_unique<Impl>(t,i,std::move(s))){
    impl_->scoutChange=[this](ObjectNode& object,uint16_t id,bool place){scoutMarker(object,id,place);};
}
RemoteGameWorld::~RemoteGameWorld(){
    // Resolver callbacks must still see the live world/factory while concrete
    // actors remove themselves from the shared response and identity managers.
    destroyObjects();
}
void RemoteGameWorld::completeConstructedObject(ObjectNode& object,uint16_t id,
        const ObjectNetworkRegistrationServices& services){
    auto& s=*impl_;const auto pending=s.unresolvedObjects.find(id);
    demand(pending!=s.unresolvedObjects.end(),"Remote object completion requires an actual pending server announcement");
    demand(services.templateId&&services.templateClass&&(services.simpleComponent||services.soldierComponent),
        "Remote object completion requires actual template and network component owners");
    const auto definition=s.templates.find(pending->second);
    demand(definition&&services.templateId(object)==pending->second&&
        services.templateClass(object)==definition->templateClass,
        "Constructed remote object differs from its announced ordered template");
    demand(!s.network.descriptors().count(id),"Remote object completion would replace an existing descriptor");
    s.publishActor(object,id,services);
}
void RemoteGameWorld::applyEvent(const net::StartupEvent& event){
    auto& s=*impl_;
    if(const auto* rules=std::get_if<net::ServerGameRulesEvent>(&event)){
        s.cameraRules=*rules;s.roundTimeLimit=rules->timeLimit;
    }else if(const auto* sync=std::get_if<net::ServerTimerSyncEvent>(&event))s.roundTimeLimit=sync->timeLimit;
    else if(const auto* special=std::get_if<net::ServerSpecialGameEvent>(&event)){
        auto* player=s.players.localHumanPlayer();if(!player)return;
        if(special->kind==1)player->setNetworkField19c(1.f);
        else if(special->kind==0&&s.actors){
            // BFPlayer +0x78 is the default vehicle, which can remain the
            // soldier while the player's control object is a vehicle station.
            auto* soldier=player->identity().defaultVehicle();
            if(soldier&&s.actors->soldierLife(*soldier))s.actors->owner(*soldier)->triggerSoldierRefillSound();
        }
    }else if(const auto* reset=std::get_if<net::ServerResetMapEvent>(&event)){
        s.exitPath.clear();
        s.vehicles.flight().resetPresentation();
        if(s.peerClock)s.peerClock.emplace();
        const auto highest=s.network.regressNetworkableIds();
        if(s.settings.objectives)s.settings.objectives->clientObjectives.clear();
        if(uint32_t(highest)!=reset->highestNetworkId)
            std::clog<<"Remote map reset found highest network ID "<<highest<<", server reported "<<reset->highestNetworkId<<'\n';
    }else if(const auto* simulation=std::get_if<net::ServerSimulationEvent>(&event)){
        auto* local=s.players.localHumanPlayer();
        demand(local,"Server simulation message arrived before local player creation");
        s.simulationActive=simulation->active;
        s.exitPath.clear();s.pendingCanopy.reset();s.vehicles.flight().resetPresentation();
        if(s.peerClock)s.peerClock.emplace();
        local->identity().actions().clear(0);s.confirmedInput.reset();
        s.zoomedInputs.clear();
    }else if(const auto* status=std::get_if<net::ServerGameStatusEvent>(&event)){
        s.gameStatus=status->status;
        if(s.gameStatus!=1){
            s.vehicles.flight().resetPresentation();
            s.exitPath.clear();s.pendingCanopy.reset();
        }
    }else if(const auto* value=std::get_if<net::ServerCreateObjectEvent>(&event)){
        if(!s.network.descriptors().count(value->networkId))s.unresolvedObjects[value->networkId]=value->templateId;
        s.create(*value);
    }
    else if(const auto* value=std::get_if<net::ServerCreateMultipleObjectsEvent>(&event)){
        for(unsigned i=0;i<value->count;++i){const auto id=uint16_t(value->firstNetworkId+i);
            if(!s.network.descriptors().count(id))s.unresolvedObjects[id]=value->templateId;
        }
        for(unsigned i=0;i<value->count;++i)s.create({value->templateId,uint16_t(value->firstNetworkId+i),net::ServerCreateObjectEvent::Transform{}});
    }else if(const auto* value=std::get_if<net::ServerCreatePlayerEvent>(&event)){
        if(!s.network.descriptors().count(value->networkId))s.unresolvedPlayers[value->networkId]=value->playerId;
        s.createPlayer(*value);
    }
    else if(const auto* value=std::get_if<net::ServerDestroyPlayerEvent>(&event)){
        s.destroyPlayer(value->playerId);
    }else if(const auto* value=std::get_if<net::ServerSetVehicleEvent>(&event)){
        if(auto* player=s.players.findId(value->playerId))s.enter(*player,value->vehicleId,value->makeDefault);
    }else if(const auto* value=std::get_if<net::ServerExitVehicleEvent>(&event)){
        if(auto* player=s.players.findId(value->playerId))s.exitVehicle(*player,value->exitPlayer);
    }else if(const auto* camera=std::get_if<net::ServerTemporaryCameraEvent>(&event)){
        s.applyTemporaryCamera(camera->networkId);
    }else if(const auto* pickup=std::get_if<net::ServerHandlePickupEvent>(&event)){
        auto* player=s.players.findId(pickup->playerId);auto item=s.network.objects().find(pickup->itemNetworkId);
        if(player&&item!=s.network.objects().end()&&s.actors){
            auto* soldier=player->controlState().controlled;
            const auto* definition=s.actors->definitionFor(*item->second);
            if(soldier&&s.actors->soldierLife(*soldier)&&definition&&definition->kit)s.actors->pickupKit(*soldier,*item->second);
        }
    }else if(const auto* stats=std::get_if<net::ServerWeaponStatisticsEvent>(&event)){
        if(auto* player=s.players.findId(stats->playerId)){
            for(size_t i=0;i<stats->entries.size()&&i<=stats->lastIndex;++i){
                const auto& entry=stats->entries[i];
                player->setWeaponStatistic(stats->kind,entry.templateId,entry.count);
            }
        }
    }else if(const auto* score=std::get_if<net::ServerScoreMessageEvent>(&event)){
        auto* player=s.players.findId(score->playerId);
        if(player){
            if(score->reason==7)player->setAlive(true);
            else if(score->reason==4||score->reason==5){
                auto* soldier=player->identity().defaultVehicle();
                if(soldier&&s.actors&&s.actors->soldierLife(*soldier))s.actors->dropKit(*soldier);
                player->setAlive(false);
            }
            else if(score->reason==3&&score->detail){
                if(auto* victim=s.players.findId(score->detail->otherPlayerId))victim->setAlive(false);
            }
        }
    }else if(const auto* triggered=std::get_if<net::ServerTriggerObjectSpawnerEvent>(&event)){
        demand(s.settings.levelObjectIdentities,"Spawner notification requires the original ObjectManager");
        const auto& spawners=s.settings.levelObjectIdentities->objectSpawners();
        const auto found=spawners.find(triggered->objectId);
        if(found!=spawners.end()){
            auto* object=found->second;
            auto* owner=s.actors?s.actors->owner(*object):nullptr;
            if(!owner&&s.settings.placedObjectOwner)owner=s.settings.placedObjectOwner(*object);
            demand(owner,"Registered spawner lacks its concrete constructor");
            owner->playEffectOnObjectSpawner();
        }
    }else if(const auto* change=std::get_if<net::ServerSetPlayerNameEvent>(&event)){
        if(auto* player=s.players.findId(change->playerId))player->identity().setName(change->name,s.names);
    }else if(const auto* value=std::get_if<net::ServerSetTeamEvent>(&event)){
        auto* player=s.players.findId(value->playerId);if(player)player->setTeam(value->team,[&]{return s.players.localHumanPlayer();},s.settings.languageDirectoryUpdate);
    }else if(const auto* value=std::get_if<net::ServerDestroyObjectEvent>(&event)){
        const auto found=s.network.objects().find(value->networkId);
        demand(found!=s.network.objects().end(),"Remote destroy refers to an unregistered object");
        auto& object=*found->second;
        if(object.destroyed)return;
        demand(s.settings.destruction,"Remote destruction needs the level's shared queue");
        s.releaseObjectBindings(object);
        if(s.camera(value->networkId)){
            s.network.removeClientObject(object,s.cameraWorld.networkServices());
            originalDestroyRootComposite136(object,*s.settings.destruction);
        }else{
            demand(s.actors&&(s.actors->component(object)||s.actors->soldier(object)||s.actors->projectile(object)||
                ((object.templateClass==0x9496||object.templateClass==0x949a||object.templateClass==0x94a5||isObjectiveTemplate161(object.templateClass))&&s.actors->vehiclePart(object))),"Remote destroy requires its constructed actor");
            s.network.removeClientObject(object,s.actors->registration());
            s.actors->requestDestroy(object);
        }
    }else if(const auto* level=std::get_if<net::SetLevelEvent>(&event)){
        demand(!s.receivedLevel&&s.network.descriptors().empty(),"Remote level transition requires teardown of the previous world");s.receivedLevel=true;
        s.roundTimeLimit=level->timeLimit;
    }else if(const auto* value=std::get_if<net::ServerDatabaseCompleteEvent>(&event)){
        demand(!s.database,"Remote database is already registered");
        demand(s.unresolvedObjects.empty()&&s.unresolvedPlayers.empty(),"Remote database still contains unconstructed server objects or players");
        demand(s.players.localHumanPlayer(),"Remote database requires its actual local player");
        demand(s.settings.spawnPoints&&s.settings.scores,"Remote database requires existing level spawn and score managers");
        demand(value->spawnPointManagerId&&value->scoreManagerId&&value->spawnPointManagerId!=value->scoreManagerId,
            "Remote database requires distinct server-assigned manager IDs");
        demand(!s.network.descriptors().count(value->spawnPointManagerId)&&!s.network.descriptors().count(value->scoreManagerId),
            "Remote manager ID collides with an existing network owner");
        // Original consumer: init(nullptr), addNetworkable(spawn), then the
        // same two operations on the existing ScoreManager, before its ACK.
        s.settings.spawnPoints->initializeNetwork();
        s.network.addNetworkable(*s.settings.spawnPoints,value->spawnPointManagerId,s.game());
        s.settings.scores->initializeNetwork();
        s.network.addNetworkable(*s.settings.scores,value->scoreManagerId,s.game());
        s.database=*value;
    }
    // Other metadata/status/UI events have separate owners.
}
std::optional<uint8_t> RemoteGameWorld::gameStatus()const{return impl_->gameStatus;}
bool RemoteGameWorld::simulationActive()const{return impl_->simulationActive;}
std::optional<std::string> RemoteGameWorld::roundClockText()const{
    // The gameplay event handler sets the limit. WorldPref uses the map tick
    // synchronized by control corrections and advanced by simulateFrame.
    return originalRoundClockText(impl_->roundTimeLimit,impl_->worldSeconds());
}
void RemoteGameWorld::setClientsidePrediction(bool enabled){
    if(impl_->settings.clientsidePrediction!=enabled){impl_->resetGround();impl_->vehicles.clear();}
    impl_->settings.clientsidePrediction=enabled;
}
void RemoteGameWorld::updateControlledObjects(float seconds){
    auto& s=*impl_;auto* player=localPlayer();
    auto* current=player?player->controlState().controlled:nullptr;
    const auto movement=std::exchange(s.pendingInfantry,std::nullopt);
    if(s.settings.clientsidePrediction&&current&&s.settings.terrainHeight){
        if(auto* camera=s.freeCamera(*current)){
            camera->updateTerrainHeight(s.settings.terrainHeight);
            return;
        }
    }
    if(!s.settings.clientsidePrediction||!current||!s.actors||!s.actors->owner(*current))return;
    const auto seat=s.stationOccupants.find(current);
    bool updated=false;
    const auto handleUpdate=[&]{
        s.actors->updateControlledObject(*current,seat==s.stationOccupants.end()?nullptr:seat->second.previous,seconds);
        updated=true;
    };
    if(movement&&movement->object==current&&s.settings.infantryTerrain){
        if(s.actors->advanceGroundInfantry(*current,*s.settings.infantryTerrain,movement->input,movement->before,
            movement->scales,s.settings.placedObjectOwner,true,handleUpdate,s.network.movingObjectFlag()!=0)){
            s.recordGround(*s.actors->owner(*current),movement->sequence);
            s.lastGroundInput=movement->sequence;
        }
    }
    if(!updated)handleUpdate();
}
void RemoteGameWorld::updateLocalFeedback(float seconds){
    auto* player=localPlayer();if(!player)return;
    player->setNetworkField19c(std::max(0.f,player->networkField19c()-seconds));
    if(auto* node=player->identity().defaultVehicle();node&&impl_->actors)
        if(auto* composite=impl_->actors->owner(*node))if(auto* soldier=composite->soldier())soldier->refillSoundElapsed+=seconds;
}
void RemoteGameWorld::dispatchReplicatedWeaponTriggers(){
    // GameClient::simulateFrame 0x407330 sends primary then alternate before
    // updatePlayers assigns Game::currentInputIndex for this local input.
    impl_->replicatedWeaponFrame(false,0);
}
void RemoteGameWorld::updateReplicatedHandWeapons(float seconds){
    if(auto* player=localPlayer()){
        const auto& actions=player->identity().actions().queuedActions();
        if(!actions.empty()&&actions.back().index)impl_->currentInputIndex=*actions.back().index;
    }
    impl_->replicatedWeaponFrame(true,seconds);
}
void RemoteGameWorld::updateAircraftParts(float step){
    if(impl_->actors)impl_->actors->updateAircraftParts(step,impl_->separatelySimulatedVehicle);
}
void RemoteGameWorld::updateVehicleSprings(float step){
    auto& s=*impl_;
    s.separatelySimulatedVehicle=nullptr;
    if(!s.actors||!s.settings.infantryTerrain)return;
    auto* p=localPlayer();auto* controlled=p?p->controlState().controlled:nullptr;
    if(controlled&&s.settings.clientsidePrediction&&p->alive()){
        const auto& actions=p->identity().actions().queuedActions();
        if(actions.empty()&&s.vehicles.retains(*controlled))s.separatelySimulatedVehicle=controlled;
        else if(!actions.empty()&&actions.back().index&&s.vehicles.advance(*s.actors,*controlled,*s.settings.infantryTerrain,
                originalServerActionInput(actions.back().payload),step,*actions.back().index,true))s.separatelySimulatedVehicle=controlled;
    }
    s.actors->updateVehicleSprings(step,s.separatelySimulatedVehicle);
}
void RemoteGameWorld::solveVehicleWheels(){
    auto& s=*impl_;
    if(!s.actors)return;
    // simulateFrame (0x40749c, 0x4074bc): ordinary responses can queue an
    // impulse on the separately controlled vehicle before its own solve.
    s.actors->solveVehicleWheels(s.settings.infantryTerrain,s.separatelySimulatedVehicle,
        s.separatelySimulatedVehicle&&s.vehicles.contactsPendingFor(*s.separatelySimulatedVehicle));
    if(s.settings.infantryTerrain)s.vehicles.finishContacts(*s.actors,*s.settings.infantryTerrain);
    s.separatelySimulatedVehicle=nullptr;
}
void RemoteGameWorld::applyLocalStationInput(const AiPlayerInput& input,float step){
    auto* local=localPlayer();if(!local||!local->alive()||!impl_->actors)return;
    if(auto* station=local->controlState().controlled;station&&impl_->actors->owner(*station)&&
        !impl_->actors->soldierLife(*station)){
        const auto& actions=local->identity().actions().queuedActions();
        if(!actions.empty()&&actions.back().index){
            if(impl_->settings.clientsidePrediction){
                const auto sequence=*actions.back().index;
                impl_->vehicles.beforeInput(*impl_->actors,*station,sequence);
                if(!impl_->vehicles.retains(*station))impl_->vehicles.stationAngles.beforeInput(*impl_->actors,*station,sequence);
            }
            impl_->actors->predictStationWeapons(*station,input,*actions.back().index);
        }
    }
    if(auto* station=local->controlState().controlled;station&&impl_->settings.clientsidePrediction)
        impl_->actors->sampleStationMotion(*station,input,false,step);
    impl_->actors->sampleStationCamera(*local,input,step,impl_->cameraRules?&*impl_->cameraRules:nullptr);
}
bool RemoteGameWorld::localFreeCameraEnabled()const{
    const auto* local=localPlayer();
    return impl_->cameraWorld.enableFreeCamera!=0&&local&&local->controlState().controlled&&
        impl_->freeCamera(*local->controlState().controlled);
}
void RemoteGameWorld::applyLocalCameraInput(const AiPlayerInput& input,float seconds){
    if(!impl_->settings.clientsidePrediction||!localFreeCameraEnabled())return;
    impl_->freeCamera(*localPlayer()->controlState().controlled)->applyFlightInput(input,seconds);
}
#include "remote_artillery180.inc"
void RemoteGameWorld::sampleEngineSounds(){
    if(impl_->actors)impl_->actors->sampleVehicleSounds(localPlayer(),0x9476);
}
void RemoteGameWorld::updateTemporaryCameras(float seconds){
    auto& s=*impl_;
    for(auto i=s.temporaryCameras.begin();i!=s.temporaryCameras.end();){
        auto* node=*i;auto& camera=*s.actors->owner(*node)->camera();
        if(camera.temporaryTime!=-1&&!(node->flags&1)){
            const float remaining=camera.temporaryTime-seconds;
            if(remaining<=0)s.actors->clearTemporaryCamera(*node);
            else camera.temporaryTime=remaining;
        }
        if(camera.temporaryTime==-1)i=s.temporaryCameras.erase(i);else ++i;
    }
}
void RemoteGameWorld::sampleRotationSounds(){
    if(impl_->actors)impl_->actors->sampleVehicleSounds(localPlayer(),0x947d);
}
void RemoteGameWorld::checkProjectileMessages(float seconds){
    if(impl_->actors)impl_->actors->advanceProjectileMessages(seconds);
}
void RemoteGameWorld::advanceSimulationTick(){
    if(impl_->gameStatus==1)impl_->simulationTick=impl_->simulationTick.value_or(0)+1;
}
void RemoteGameWorld::applyGhosts(const net::NetworkGhostBatch& batch){
    auto& s=*impl_;const float time=float(1000.0*(double(batch.simulationFrame)/double(s.settings.simulationFps)));
    auto* log=s.settings.movementLog.get();
    if(log&&!log->recording())log=nullptr;
    if(log)log->batch(batch.simulationFrame,batch.localDeliveryUs);
    if(batch.control){
        const auto& control=*batch.control;auto* player=s.players.localHumanPlayer();
        demand(player,"Remote correction requires the actual local player");
        auto& actions=player->identity().actions();
        const auto older=actions.olderThan(control.inputSequence);
        const auto object=s.network.objects().find(control.networkId);
        const bool found=object!=s.network.objects().end();
        const bool localControl=found&&player->controlState().controlled==object->second;
        auto* controlledCamera=found?s.freeCamera(*object->second):nullptr;
        auto* actor=localControl&&s.actors&&!controlledCamera?s.actors->owner(*object->second):nullptr;
        MovementCorrection observation;
        ObjectNode* tracked=log&&localControl?object->second:nullptr;
        auto* view=player->controlState().selectedCamera;
        V3 before{},beforeForward{},confirmedPosition{};
        bool matchedHistory=false;
        if(tracked){
            observation.firstControl=s.loggedControl!=control.networkId;
            s.loggedControl=control.networkId;
            if(controlledCamera){
                observation.station=observation.vehicle=controlledCamera->definition().name;
            }else if(actor){
                observation.station=actor->definition()->name;
                if(auto* life=actor->soldier())observation.soldierState=life->stateBits;
                if(auto* root=s.actors->owner(tracked->root())){
                    observation.vehicle=root->definition()->name;
                    if(auto* physics=root->dynamicPhysics()){
                        observation.speed=simd_length(physics->linear.velocity);observation.immersion=physics->underwater;
                    }
                }
            }
            before=tracked->worldPosition();beforeForward=(view?view:tracked)->worldTransform().columns[2].xyz;
            observation.frame=batch.simulationFrame;observation.ack=uint32_t(control.inputSequence);
            observation.id=control.networkId;observation.alive=player->alive();
            observation.prediction=s.settings.clientsidePrediction;
            observation.repeatedAck=s.confirmedInput&&*s.confirmedInput==control.inputSequence;
            observation.pending=uint32_t(actions.size()-older);
            if(observation.pending&&actions.queuedActions()[older].index==observation.ack)--observation.pending;
        }
        s.replayLanding.reset();
        ObjectSimpleOwner136* groundActor=nullptr;
        std::map<uint32_t,RemoteLadderPose178> ladderPoses;
        if(actor&&actor->soldier()&&player->alive()&&s.settings.clientsidePrediction&&s.settings.infantryTerrain&&
            !object->second->parent&&s.firstInfantryLookInput&&actor->dynamicPhysics()&&actor->dynamicResponse())
            groundActor=actor;
        const bool controlledStation=actor&&player->alive()&&!actor->soldier()&&actor->pco();
        const bool predict=found&&s.settings.clientsidePrediction&&!controlledStation&&(!s.settings.infantryTerrain||
            (controlledCamera&&object->second==player->controlState().controlled&&object->second==player->identity().defaultVehicle()));
        bool restoredVehicle=false;
        ObjectFreeCameraOwner* replayCamera=nullptr;
        if(found){
            if(predict&&actions.size()-older>1){
                replayCamera=controlledCamera;
                demand(replayCamera&&s.settings.terrainHeight&&object->second==player->controlState().controlled&&
                    object->second==player->identity().defaultVehicle()&&replayCamera->occupyingPlayer()==player,
                    "Remote correction replay requires pending local-input simulation");
            }
            if(groundActor&&!s.groundSamples.empty()){
                const auto it=std::find_if(s.groundSamples.begin(),s.groundSamples.end(),
                    [&](const auto& sample){return sample.first==uint32_t(control.inputSequence);});
                for(const auto& [sequence,state]:s.groundSamples)
                    if(int32_t(sequence-uint32_t(control.inputSequence))>0&&state.ladder&&state.ladder->selection.sampled)
                        ladderPoses.emplace(sequence,*state.ladder->selection.sampled);
                matchedHistory=it!=s.groundSamples.end();
                s.restoreGround(*groundActor,it!=s.groundSamples.end()?it->second:s.groundSamples.front().second);
                s.resetGround(false);
            }
            if(controlledStation&&s.settings.clientsidePrediction)
                restoredVehicle=s.vehicles.restore(*s.actors,*object->second,uint32_t(control.inputSequence));
            matchedHistory=matchedHistory||restoredVehicle;
            if(tracked&&matchedHistory){
                confirmedPosition=tracked->worldPosition();
                const auto v=actor->dynamicPhysics()->linear.velocity;
                observation.predictedAckVelocity=std::array<float,3>{v.x,v.y,v.z};
            }
            const auto defaultCamera=player->controlState().defaultCamera;
            const bool initial=!(s.cameraWorld.enableFreeCamera==0&&!player->alive()&&defaultCamera&&
                *defaultCamera==object->second);
            s.applyDescriptor(control.networkId,control.state,control.compressionOrigin,time,initial,{},&control,
                tracked?&observation.serverAckVelocity:nullptr);
            // A second packet can confirm the same input while omitting fields
            // already sent. Keep the first correction as its replay baseline.
            if(restoredVehicle)s.vehicles.retainConfirmation(*s.actors,*object->second,uint32_t(control.inputSequence));
            if(tracked&&matchedHistory)
                observation.authorityError=simd_distance(confirmedPosition,tracked->worldPosition());
            // predictPlayerTriggers(+4) re-applies pending numbered selections on top
            // of the authoritative item without replaying the local menu notification.
            if(s.settings.clientsidePrediction&&s.actors&&player->alive()&&object->second==player->controlState().controlled&&
                object->second==player->identity().defaultVehicle()&&s.actors->soldierLife(*object->second)){
                for(const auto& action:actions.queuedActions())
                    if(action.index&&(action.payload.buttons&(0xffu<<6))&&int32_t(*action.index-uint32_t(control.inputSequence))>0)
                        s.actors->applyNumberedWeaponInput(*object->second,originalServerActionInput(action.payload),true);
            }
        }
        // handleCorrection removes the older prefix before looking up the object.
        // A late correction after destruction leaves the surviving actions queued.
        if(!s.zoomedInputs.empty()){
            for(size_t i=0;i<older;++i)
                if(auto index=actions.queuedActions()[i].index)s.zoomedInputs.erase(*index);
            s.zoomedInputs.erase(uint32_t(control.inputSequence));
        }
        actions.discardPrefix(older);
        // 40c730–40c7c0: the correction restores the shared map clock even
        // when the native movement solver for this particular mount is incomplete.
        // Every later retained input represents one simulateFrame in a running round.
        const bool hasClockCorrection=found&&s.settings.clientsidePrediction&&actions.size();
        uint32_t replayTicks=0;
        if(hasClockCorrection&&s.gameStatus==1){
            const bool consumesAcknowledged=(!groundActor&&!controlledStation)||actions.nextQueued()->index==uint32_t(control.inputSequence);
            replayTicks=uint32_t(actions.size())-unsigned(consumesAcknowledged);
        }
        if(groundActor){
            const auto confirmed=uint32_t(control.inputSequence);
            s.reconcileCanopy(*groundActor,confirmed);
            if(!s.exitPath.empty()&&int32_t(batch.simulationFrame-s.exitPath.back().frame)>=0)s.exitPath.clear();
            s.recordGround(*groundActor,confirmed);s.lastGroundInput=confirmed;
            if(actions.size())s.simulationTick=batch.simulationFrame;
            // A repeated confirmation has already consumed its own action.
            // Only newer input can be reapplied to the new authoritative pose.
            if(actions.size()&&actions.nextQueued()->index==confirmed)actions.consume();
            s.predictedScales.forgetThrough(confirmed);
            for(const auto& action:actions.queuedActions()){
                // handleCorrection (40cc60..40cc78) routes each remaining
                // action through the current player. The server can confirm
                // the dismount before this client received its seat change.
                if(!action.index||int32_t(*action.index-confirmed)<=0)continue;
                auto input=originalServerActionInput(action.payload);
                s.predictCanopy(*groundActor,input,*action.index);
                const auto pose=ladderPoses.find(*action.index);
                auto before=s.actors->prepareLadderInput(groundActor->object(),s.settings.infantryTerrain,input,
                    pose==ladderPoses.end()?nullptr:&pose->second);
                before.lookScale=s.lookScale(*action.index);
                auto scales=s.actors->applyInfantryAnimationInput(groundActor->object(),input,1.f/s.settings.simulationFps,true,before.lookScale);
                // The replay skips the animation transitions, so it has no turn or movement scale of its own: it
                // turns and moves as the live prediction of this input did (and as the server did), not at full
                // speed, so a correction no longer throws the view forward while the stance slows turning (0.19.1).
                if(const auto predicted=s.predictedScales.find(*action.index))scales=*predicted;
                if(!s.actors->advanceGroundInfantry(groundActor->object(),*s.settings.infantryTerrain,
                    input,before,scales,s.settings.placedObjectOwner,false,[&]{
                        s.actors->updateControlledObject(groundActor->object(),nullptr,1.f/s.settings.simulationFps,true);
                    },false,s.exitPose(*s.simulationTick+1)))break;
                ++observation.replayed;
                s.recordGround(*groundActor,*action.index);s.lastGroundInput=*action.index;
                advanceSimulationTick();
            }
            // A delayed moving-support update can still describe a descent
            // even though the numbered inputs after it reached solid ground.
            // Trust only a complete replay with a fresh terrain contact.
            if(matchedHistory&&s.network.movingObjectFlag()&&actions.size()&&s.groundSamples.size()==actions.size()+1){
                const auto& from=s.groundSamples.front().second;
                const auto& end=s.groundSamples.back().second;
                if(!from.support.hasContact()&&from.physics.velocity.y<0&&
                   end.support.hasContact()&&end.support.terrain&&end.terrainIntersection&&end.underwater==0)
                    s.replayLanding=SoldierNetworkable151::Landing{end.pose.columns[3].xyz,end.support.normal};
            }
        }
        if(predict&&actions.size()){
            s.simulationTick=batch.simulationFrame;
            actions.consume();
            if(replayCamera)for(const auto& action:actions.queuedActions()){
                replayCamera->replayInput(originalServerActionInput(action.payload),*player,s.cameraWorld.enableFreeCamera!=0,
                    1.f/s.settings.simulationFps,s.settings.terrainHeight);
                ++observation.replayed;advanceSimulationTick();
            }
        }
        std::optional<uint32_t> firstStationAction;
        if(restoredVehicle)s.vehicles.stationAngles.clear(); // The chassis snapshot already contains its input axes.
        else if(controlledStation&&s.settings.clientsidePrediction)
            firstStationAction=s.vehicles.stationAngles.acknowledge(*object->second,uint32_t(control.inputSequence));
        if(hasClockCorrection&&controlledStation){
            if(actions.nextQueued()->index==uint32_t(control.inputSequence))actions.consume();
            // A correction can be the first airborne or clear-road pose. Retail
            // invokes mobile physics for each later action even if the client
            // could not simulate the previous terrain or vehicle contact.
            bool replayVehicle=s.settings.infantryTerrain!=nullptr;
            if(replayVehicle&&!restoredVehicle&&!actions.queuedActions().empty())
                s.vehicles.beforeInput(*s.actors,*object->second,uint32_t(control.inputSequence)+1);
            for(const auto& action:actions.queuedActions()){
                if(!action.index||int32_t(*action.index-uint32_t(control.inputSequence))<=0)continue;
                const auto input=originalServerActionInput(action.payload);
                const float step=1.f/s.settings.simulationFps;
                // A seat change can leave earlier, unrelated inputs in the queue.
                // Restore the pre-input state when the first action for this seat is reached.
                if(firstStationAction&&*firstStationAction==*action.index)
                    s.vehicles.stationAngles.rewind(*s.actors);
                if(firstStationAction&&int32_t(*action.index-*firstStationAction)>=0)
                    s.vehicles.stationAngles.beforeInput(*s.actors,*object->second,*action.index);
                s.actors->sampleStationMotion(*object->second,input,true,step);
                if(replayVehicle){
                    replayVehicle=s.vehicles.advance(*s.actors,*object->second,*s.settings.infantryTerrain,input,step,*action.index);
                    if(replayVehicle)++observation.replayed;
                }
            }
        }
        if(restoredVehicle&&s.vehicles.flight().retainedRoot()==object->second){
            if(s.gameStatus==1&&observation.replayed==replayTicks)
                s.vehicles.flight().finishCorrection(batch.simulationFrame,replayTicks,s.settings.simulationFps,
                    s.network.interpolationTime());
            else s.vehicles.flight().resetPresentation();
        }
        if(hasClockCorrection){
            s.simulationTick=batch.simulationFrame+replayTicks;
            // handleCorrection 0x40cc28 writes each replayed action's own
            // index to Game+0x70. Peer trigger dispatch precedes the next input.
            const auto& retained=actions.queuedActions();
            if(replayTicks&&!retained.empty()&&retained.back().index)
                s.currentInputIndex=*retained.back().index;
        }
        if(tracked&&player->controlState().controlled==tracked&&player->controlState().selectedCamera==view&&player->alive()==observation.alive){
            observation.path=groundActor?"infantry":controlledStation?(tracked->parent?"seat":"vehicle"):controlledCamera?"camera":"other";
            const auto position=tracked->worldPosition();const auto shift=position-before;
            observation.displacement=simd_length(shift);
            observation.position={position.x,position.y,position.z};observation.shift={shift.x,shift.y,shift.z};
            const auto after=(view?view:tracked)->worldTransform().columns[2].xyz;
            observation.aimDegrees=std::atan2(simd_length(simd_cross(beforeForward,after)),simd_dot(beforeForward,after))*180./3.141592653589793;
            log->correction(observation);
        }
        s.confirmedInput=control.inputSequence;
    }
    for(const auto& record:batch.records){
        if(record.action==net::NetworkGhostRecord::Action::None)continue;
        const auto descriptor=s.network.descriptors().find(record.networkId);
        if(descriptor==s.network.descriptors().end())continue; // Original length-bounded skip.
        if(auto* player=descriptor->second->rootNetworkable().player()){
            if(record.action==net::NetworkGhostRecord::Action::Update){
                const bool first=!player->ghostActive();
                s.applyDescriptor(record.networkId,record.state,batch.compressionOrigin(),time,record.initial||first,
                    [&]{if(first)player->setGhostActive(true);});
            }else if(record.action==net::NetworkGhostRecord::Action::Deactivate)player->setGhostActive(false);
            continue;
        }
        if(auto* manager=descriptor->second->rootNetworkable().manager()){
            if(record.action==net::NetworkGhostRecord::Action::Update){
                const bool first=!manager->networkState().ghostActive;
                s.applyDescriptor(record.networkId,record.state,batch.compressionOrigin(),time,record.initial||first,[&]{if(first)manager->setGhostActive(true);});
            }else if(record.action==net::NetworkGhostRecord::Action::Deactivate)manager->setGhostActive(false);
            continue;
        }
        const auto& root=descriptor->second->rootNetworkable();
        auto* component=root.camera();auto* simple=root.simpleObject();
        auto* position=root.position();auto* part=root.vehiclePart();
        auto* soldier=root.soldier();auto* projectile=root.projectile();
        demand(component||simple||position||part||soldier||projectile,"Remote player/component state needs its original receive consumer");
        auto* object=root.associatedObject();
        const auto& state=component?component->state():simple?simple->state():position?position->state():soldier?soldier->state():projectile?projectile->state():part->state();
        const auto setActive=[&](bool value){
            if(component)component->setGhostActive(value);
            else if(simple)simple->setGhostActive(value);
            else if(position)position->setGhostActive(value);
            else if(soldier)soldier->setGhostActive(value);
            else if(projectile)projectile->setGhostActive(value);
            else part->setGhostActive(value);
        };
        if(record.action==net::NetworkGhostRecord::Action::Update){
            const bool first=!state.field0c;
            s.applyDescriptor(record.networkId,record.state,batch.compressionOrigin(),time,record.initial||first,[&]{
                if(first){object->updateFlags(0,1);setActive(true);}
            });
        }else if(record.action==net::NetworkGhostRecord::Action::Deactivate){
            auto* local=s.players.localHumanPlayer();
            if(state.ownerPlayerId<0){
                if(local&&local->controlState().controlled!=object)object->updateFlags(1,0);
            }else{
                // 3e0264 preserves owner ID in r4 for getPlayerFromId; this is
                // the owning player's remote flag, not the local human's.
                auto* owner=s.players.findId(state.ownerPlayerId);
                if(owner&&owner->isRemote())object->updateFlags(1,0);
            }
            setActive(false);
        }
    }
    if(batch.control&&batch.control->feedbackFlag){
        if(auto* local=s.players.localHumanPlayer())local->setNetworkField19c(1.f);
    }
    if(s.peerClock)s.peerClock->observe(batch.simulationFrame);
}
void RemoteGameWorld::setConnectionType(int type){
    // GameClient::setConnectionType 408f58..408f84 copies words 4 and 5
    // into NetworkManager +44/+48. Type 6 leaves both values unchanged.
    if(const auto profile=net::originalConnectionProfile(type)){
        impl_->network.setPredictionTimes(profile->interpolationMs,profile->extrapolationMs);
        if(!impl_->peerClock)impl_->peerClock.emplace();
    }
}
void RemoteGameWorld::predictSimulationObjects(){
    auto& s=*impl_;
    const float time=float(1000.0*s.worldSeconds());
    const float peer=s.peerClock&&s.gameStatus==1?s.peerClock->advance(time,s.settings.simulationFps,
        s.network.interpolationTime(),s.network.extrapolationTime()):time;
    const float carrier=s.peerClock&&s.gameStatus==1?s.peerClock->carrierTime(peer,s.settings.simulationFps,
        s.network.interpolationTime()):peer;
    predict(time,peer,carrier);
}
void RemoteGameWorld::predict(float time){predict(time,time,time);}
void RemoteGameWorld::predict(float time,float peerTime,float carrierTime){
    auto& s=*impl_;auto* local=s.players.localHumanPlayer();if(!local)return;
    const auto activeObject=[](const NetworkableReference& root){
        if(auto* c=root.camera())return bool(c->state().field0c);
        if(auto* c=root.simpleObject())return bool(c->state().field0c);
        if(auto* c=root.vehiclePart())return bool(c->state().field0c);
        if(auto* c=root.position())return bool(c->state().field0c);
        if(auto* c=root.soldier())return bool(c->state().field0c);
        if(auto* c=root.projectile())return bool(c->state().field0c);
        return false;
    };
    // GameClient::predict 40d730..40d85c gates the *descriptor* on its first
    // member, then visits every component in every group, including LOD aliases.
    const auto lag=s.network.interpolationTime(),lead=s.network.extrapolationTime(),mode=s.network.predictionMode();
    PeerMovementStep peak;
    ObjectNode* peakObject=nullptr;
    auto* log=s.settings.movementLog.get();
    if(log&&!log->recording())log=nullptr;
    auto* controlled=local->controlState().controlled;
    const auto* localRoot=controlled?&controlled->root():nullptr;
    for(const auto& [id,descriptor]:s.network.descriptors()){
        if(!activeObject(descriptor->rootNetworkable()))continue;
        for(const auto& group:descriptor->properties())for(const auto& member:group){
            auto* object=member.associatedObject();
            if(!object||object==local->controlState().controlled||object==local->identity().defaultVehicle())continue;
            const bool trackRoot=log&&!object->parent&&object!=localRoot;
            const auto* peer=trackRoot&&member.simpleObject()&&s.actors?s.actors->owner(*object):nullptr;
            const bool track=trackRoot&&(member.soldier()||(peer&&peer->pco()));
            V3 before{};if(track)before=object->worldPosition();
            // The driver predicts the hull. A passenger predicts only their
            // own station. Sample the other player's hull and its moving
            // camera parents together, without the passenger's input lead.
            float actorTime=peerTime;
            if(localRoot && &object->root()==localRoot){
                const bool own=controlled==localRoot||descriptor->rootNetworkable().associatedObject()==controlled;
                actorTime=own?time:carrierTime;
            }
            if(auto* camera=member.camera())camera->predictNetwork(time,lag,lead);
            else if(auto* simple=member.simpleObject())simple->predictNetwork(actorTime,lag,lead,mode);
            else if(auto* part=member.vehiclePart())part->predict(actorTime,lag,lead);
            else if(auto* projectile=member.projectile())projectile->predict(time,lag,lead);
            else if(auto* soldier=member.soldier())soldier->predict(actorTime,lag,lead,mode);
            if(track){
                const auto distance=simd_distance(before,object->worldPosition());
                if(distance>peak.metres){
                    const auto* soldier=member.soldier();const auto* simple=member.simpleObject();
                    const auto stamp=soldier?soldier->samples().readFloat(soldier->state().baselineIndex,4):
                        simple->baseline().readFloat(simple->state().baselineIndex,4);
                    peak={id,distance,actorTime-stamp,soldier!=nullptr,{},lag,lead};peakObject=object;
                }
            }
        }
    }
    if(peakObject){
        if(auto* owner=s.actors?s.actors->owner(*peakObject):nullptr)peak.object=owner->definition()->name;
        log->peerStep(peak);
    }
    // Original GameClient40d878 explicitly predicts the unspawned local default
    // camera even though it is excluded from the normal remote-object loop.
    if(!local->alive()&&s.cameraWorld.enableFreeCamera==0&&local->controlState().defaultCamera&&*local->controlState().defaultCamera){
        auto& owner=s.cameraWorld.owner(**local->controlState().defaultCamera);
        if(auto* component=owner.networkable())component->predictNetwork(time,s.network.interpolationTime(),s.network.extrapolationTime());
    }
    // After ordinary ghosts and the dead-player camera, GameClient::predict
    // explicitly visits the controlled BFSoldier if NetworkManager+0x51 is set.
    if(s.actors&&s.network.movingObjectFlag()){
        auto* controlled=local->controlState().controlled;
        if(auto* soldier=controlled?s.actors->soldier(*controlled):nullptr)
            soldier->predict(time,lag,lead,mode,local->alive()&&s.replayLanding?&*s.replayLanding:nullptr);
    }
}
void RemoteGameWorld::destroyObjects(){
    if(impl_->peerClock)impl_->peerClock.emplace();
    impl_->engineHudOwner=impl_->engineHudStation=nullptr;
    impl_->temporaryCameras.clear();impl_->pendingCameraDelay=-1;
    impl_->scoutList.clear();impl_->activeScout=0;impl_->scoutSelection={};
    impl_->vehicles.clear();
    impl_->exitPath.clear();
    impl_->pendingCanopy.reset();
    impl_->zoomedInputs.clear();
    impl_->previousRoots.clear();impl_->previousRotations.clear();
    impl_->renderBatch.reset();
    for(const auto& [station,rider]:impl_->stationOccupants)
        if(rider.attached)impl_->actors->dismountStationObject(*station,*rider.previous);
    impl_->stationOccupants.clear();
    impl_->actorControls.clear();
    if(impl_->actors)impl_->actors->destroyObjects();
    for(const auto& camera:impl_->cameraWorld.cameras)camera->destroyConstructed();
}
bool RemoteGameWorld::playSoldierVoice(ObjectNode& object,unsigned patch){
    if(!impl_->actors)return false;
    auto* owner=impl_->actors->owner(object);return owner&&owner->playSoldierVoice(patch);
}
const ObjectSoldierLife151* RemoteGameWorld::soldierLife(ObjectNode& object)const{
    return impl_->actors?impl_->actors->soldierLife(object):nullptr;
}
ObjectSimpleOwner136* RemoteGameWorld::simpleOwner(ObjectNode& node)const{
    if(impl_->actors)if(auto* actor=impl_->actors->owner(node))return actor;
    return impl_->settings.placedObjectOwner?impl_->settings.placedObjectOwner(node):nullptr;
}
V3 RemoteGameWorld::soundRootVelocity(ObjectNode& root)const{
    if(auto* owner=simpleOwner(root)){
        if(auto* dynamic=owner->dynamicPhysics())return dynamic->linear.velocity;
        if(auto* point=owner->pointPhysics())return point->linear.velocity;
    }
    return {0,0,0};
}
ObjectResponseRegistration* RemoteGameWorld::constructionResponse(ObjectNode& object)const{
    for(const auto& owner:impl_->cameraWorld.cameras)if(owner->allocatedObject()==&object){
        auto* response=owner->response(object);return response?&response->registration:nullptr;
    }
    return impl_->actors?impl_->actors->response(object):nullptr;
}
bool RemoteGameWorld::immediateDestroy(ObjectNode& object){
    if(impl_->actors)if(auto* projectile=impl_->actors->projectile(object))scoutMarker(object,projectile->networkId(),false);
    for(auto& camera:impl_->cameraWorld.cameras)if(camera->allocatedObject()==&object){
        impl_->cameraWorld.pcos.erase(&object);
        if(impl_->cameraWorld.activeObject==&object)impl_->cameraWorld.activeObject=nullptr;
        camera->destroyConstructed();return true;
    }
    impl_->actorControls.erase(&object);
    return impl_->actors&&impl_->actors->immediateDestroy(object);
}
void RemoteGameWorld::finishObjectUpdate(){
    auto& s=*impl_;if(!s.settings.destruction||!s.settings.destruction->pending())return;
    s.settings.destruction->drain();
    if(s.actors)s.actors->discardReleasedOwners();
    auto& cameras=s.cameraWorld.cameras;
    cameras.erase(std::remove_if(cameras.begin(),cameras.end(),[](const auto& c){return !c->allocatedObject();}),cameras.end());
}
void RemoteGameWorld::visitObjects(const std::function<void(ObjectNode&,const ObjectTemplateDeclaration&)>& visitor)const{
    if(impl_->actors)impl_->actors->visit([&](ObjectNode& node,const ObjectSimpleOwner136& owner){visitor(node,*owner.definition());});
}
uint64_t RemoteGameWorld::geometryRevision()const{return impl_->actors?impl_->actors->geometryRevision():0;}
static void visitActorMeshes(RemoteActorWorld143* actors,const std::function<void(ObjectNode&,const StandardMeshInstance&)>& visitor,bool visibleOnly,bool allLodLevels,const RenderLodFrame* frame,const RemoteReplayInfantry::Draw* exterior){
    if(actors)actors->visit([&](ObjectNode& node,const ObjectSimpleOwner136& owner){
        auto* mesh=owner.geometryInstance();if(!mesh)return;
        if(visibleOnly){
            auto& root=node.root();
            if(root.templateClass==0x9495){
                auto* projectile=actors->projectile(root);
                if(projectile&&(!projectile->active()||actors->definitionFor(root)->projectile->invisible))return;
            }
            // QuadTreeCuller 1a9504/1a9818 checks this object's visible bit.
            if(exterior){
                if(!exterior->enabled(node)||(!(node.flags&2)&&!exterior->visible.count(&node)))return;
            }else if((node.flags&3)!=2)return;
            bool hidden=false;
            for(auto* ancestor=node.parent;ancestor;ancestor=ancestor->parent){
                hidden=hidden||(exterior?!exterior->enabled(*ancestor):bool(ancestor->flags&1));
                if(ancestor->templateClass==0x9493){if(hidden)return;break;}
            }
        }
        visitor(node,*mesh);
    },allLodLevels?RemoteActorWorld143::Traversal::AllLodLevels:
        visibleOnly?RemoteActorWorld143::Traversal::Render:RemoteActorWorld143::Traversal::Runtime,frame);
}
void RemoteGameWorld::visitMeshes(const std::function<void(ObjectNode&,const StandardMeshInstance&)>& visitor,bool visibleOnly,bool allLodLevels,const RenderLodFrame* frame)const{
    impl_->visitModeScenery(visibleOnly,visitor);
    visitActorMeshes(impl_->actors.get(),visitor,visibleOnly,allLodLevels,frame,nullptr);
}
void RemoteGameWorld::visitDisplayedMeshes(const std::function<void(ObjectNode&,const StandardMeshInstance&,const M4&)>& draw,bool detached,const M4* recordedEye)const{
    // The render traversal visits siblings consecutively. On a moving vehicle
    // every wheel, passenger and turret mesh shares some of the same poses.
    // Retain one ancestor per depth for this draw only. A packet or a seat
    // change between draws must be visible on the very next traversal.
    struct Ancestor {ObjectNode* object=nullptr;std::optional<M4> pose;};
    std::vector<Ancestor> branch;
    RemoteReplayInfantry::Draw exterior;
    const auto* overrides=detached?&exterior:nullptr;
    const auto resolve=[&](const auto& self,ObjectNode& node,size_t depth)->const std::optional<M4>&{
        auto& entry=branch[depth];
        if(entry.object!=&node){
            if(node.parent&&!(node.flags&ObjectNode::absoluteMode)){
                const auto& parent=self(self,*node.parent,depth-1);
                if(overrides&&overrides->relative.count(&node))
                    entry.pose=originalMatrixMultiply(overrides->relative.at(&node),parent?*parent:node.parent->worldTransform());
                else entry.pose=impl_->interpolatedPart(node,parent);
            }
            else entry.pose=impl_->interpolatedPart(node,{});
            entry.object=&node;
        }
        return entry.pose;
    };
    // Retain the camera-relative cockpit pose when replaying a recorded eye.
    // Spectator cameras instead need the occupied station's exterior selectors.
    ObjectNode* cockpitRoot=nullptr;
    M4 recordedOffset=matrix_identity_float4x4;
    RenderLodFrame frame;
    if((detached||recordedEye)&&impl_->actors){
        const auto* player=localPlayer();
        auto* station=player?player->controlState().controlled:nullptr;
        auto* owner=station?impl_->actors->owner(*station):nullptr;
        if(detached&&owner&&owner->soldier()&&player->alive())
            impl_->replayBody.prepare(exterior,*impl_->actors,*station,displayTransform(*station).columns[3].xyz);
        if(owner&&owner->pco()&&!owner->soldier()){
            if(detached)impl_->actors->exteriorStationLod(*station,frame);
            else if(localCrosshairCameraMode()==3){
                M4 eye;
                if(cameraTransform(eye,0,true)){
                    cockpitRoot=&station->root();
                    recordedOffset=*recordedEye*originalRigidInverse(eye);
                }
            }
        }
    }
    const auto poseFor=[&](ObjectNode& node){
        size_t depth=0;
        for(auto* parent=node.parent;parent;parent=parent->parent)++depth;
        if(branch.size()<=depth)branch.resize(depth+1);
        const auto& pose=resolve(resolve,node,depth);
        const auto displayed=pose?*pose:node.worldTransform();
        return cockpitRoot&&cockpitRoot==&node.root()?recordedOffset*displayed:displayed;
    };
    frame.position=[&](ObjectNode& node)->V3{return poseFor(node).columns[3].xyz;};
    impl_->visitModeScenery(true,[&](ObjectNode& node,const StandardMeshInstance& mesh){
        draw(node,mesh,node.worldTransform());
    });
    visitActorMeshes(impl_->actors.get(),[&](ObjectNode& node,const StandardMeshInstance& mesh){draw(node,mesh,poseFor(node));},true,false,&frame,overrides);
}
void RemoteGameWorld::filterLocalInfantryInput(AiPlayerInput& input){
    auto* player=localPlayer();
    if(!impl_->actors||!player||!player->alive()||controlMap()!=RemoteControlMap::Infantry)return;
    auto* soldier=player->controlState().controlled;
    const auto* life=soldier?impl_->actors->soldierLife(*soldier):nullptr;
    if(life&&life->stateMachines[0]){
        const auto flags=life->stateMachines[0]->flags();
        bool swimming=(flags&8)!=0;
        auto* camera=player->controlState().selectedCamera;
        if(const auto* terrain=impl_->settings.infantryTerrain;terrain&&camera){
            const auto state=updateSoldierSwimming(flags,terrain->waterLevel,terrain->waterLevelAt(soldier->worldPosition()),
                soldier->worldPosition().y,camera->worldPosition().y);
            if(state.transition!=SwimTransition::None)swimming=state.transition==SwimTransition::Enter;
        }
        // Keep the same controls as co-op, including the first action after
        // a server correction crosses the shoreline.
        if(swimming){input.values[0]=0;input.values[12]=0;}
    }
    auto& menu=impl_->actors->weaponSelection;
    menu.enabled=true;
    const auto routed=menu.process({0,input.test(46),input.test(47),input.test(8),input.test(23)});
    if(!routed.fire)input.values[8]=0;
    if(!routed.alternate)input.values[23]=0;
    if(routed.number){
        const unsigned channel=13+routed.number;
        input.enabled|=uint64_t(1)<<channel;input.values[channel]=1;
    }
}
void RemoteGameWorld::applyLocalInfantryInput(const AiPlayerInput& input,float seconds){
    auto* player=localPlayer();
    if(!player||!player->alive()||!impl_->actors)return;
    auto* node=player->controlState().controlled;
    if(!node||node->parent||!impl_->actors->soldierLife(*node))return;
    const auto& actions=player->identity().actions().queuedActions();
    const auto number=actions.empty()?std::optional<uint32_t>{}:actions.back().index;
    const auto pose=impl_->infantryShotCamera(*player,number);
    const M4* cameraWorld=pose?&*pose:nullptr;
    auto& soldier=*impl_->actors->owner(*node)->soldier();
    const bool normal=number&&(!soldier.lastPredictedWeaponInput||int32_t(*number-*soldier.lastPredictedWeaponInput)>0);
    if(normal){
        soldier.lastPredictedWeaponInput=*number;
        impl_->actors->predictInfantryWeapon(*node,input,*number,cameraWorld,impl_->settings.localView);
        if(node==player->identity().defaultVehicle())impl_->actors->applyNumberedWeaponInput(*node,input,false);
    }
    auto& s=*impl_;
    auto* actor=s.actors->owner(*node);
    bool move=s.settings.clientsidePrediction&&s.settings.infantryTerrain&&number&&actor->dynamicPhysics()&&actor->dynamicResponse()&&
        (!s.lastGroundInput||int32_t(*number-*s.lastGroundInput)>0)&&
        (s.groundSamples.empty()||s.groundSamples.back().first+1==*number);
    if(move&&s.groundSamples.empty())s.recordGround(*actor,*number-1);
    if(move)s.predictCanopy(*actor,input,*number);
    auto movementInput=input;
    auto before=move?s.actors->prepareLadderInput(*node,s.settings.infantryTerrain,movementInput):s.actors->groundInput(*node,input);
    if(normal)s.rememberZoom(soldier,*number);
    if(number)before.lookScale=s.lookScale(*number);
    const auto scales=s.actors->applyInfantryAnimationInput(*node,movementInput,seconds,false,before.lookScale);
    if(normal){
        impl_->actors->updateInfantryDeviation(*node,input,before); // d90a8..d9150, excluded from correction replay.
        impl_->actors->advanceInfantryWeapon(*node,*number,cameraWorld,seconds);
    }
    if(before.jumpAction!=0||before.ladderForward)s.replayLanding.reset();
    if(move){s.pendingInfantry=Impl::InfantryStep{node,*number,movementInput,before,scales};s.predictedScales.record(*number,scales);}
}
void RemoteGameWorld::beginClientFrame(double seconds,int inputCount,double fractionalTick,const std::function<void()>& receivePackets){
    // Setup saves the render history before GameClient::update receives packets.
    // Its zero-input update exception is for IGameServer (0x5d177c..0x5d17cc).
    advanceRenderTime(seconds,inputCount,fractionalTick);
    if(inputCount&&receivePackets)receivePackets();
}
void RemoteGameWorld::advanceRenderTime(double seconds,int inputCount,double fractionalTick){
    // Latch once, before receiving corrections or running physics. Sampling
    // again after simulation advances the camera by the cost of a busy tick
    // and leaves correspondingly less motion for the next display frame.
    auto& s=*impl_;s.renderTime=s.settings.presentationTime?s.settings.presentationTime():s.renderTime+seconds;
    if(!inputCount)return;
    s.renderBatch.reset();s.previousRoots.clear();s.previousRotations.clear();
    // ThreadedInput::update (0x3be2dc..0x3be2f4) publishes the first
    // scheduled input boundary, even when several samples are consumed together.
    const double elapsedSinceFirst=(inputCount-1+fractionalTick)/s.settings.simulationFps;
    s.previousFrameTime=float(s.renderTime-elapsedSinceFirst);
    s.endFrameTime=std::fma(float(inputCount),1.f/s.settings.simulationFps,s.previousFrameTime);
    if(!(s.endFrameTime>s.previousFrameTime))return;

    // storeObjectStateOfVisibleObjects 0x5c4718 keeps the controlled root
    // separately. Only live, renderable roots need a previous world matrix.
    auto* p=localPlayer();
    auto* control=p?p->controlState().controlled:nullptr;
    auto* localRoot=control?&control->root():nullptr;
    if(s.actors)for(const auto& [id,node]:s.network.objects()){
        (void)id;
        if(node->parent||node->destroyed||(node->flags&1))continue;
        if(node!=localRoot&&(node->flags&(ObjectNode::rootFlag|8))!=(ObjectNode::rootFlag|8))continue;
        if(s.actors->soldier(*node)||s.actors->component(*node))
            s.previousRoots.try_emplace(node,node==localRoot?s.vehicles.displayRoot(*node):node->worldTransform());
    }
    // storeObjectState (0x5c456c) saves rotational children's own relative
    // matrices. Nested yaw, pitch, meshes and the seat camera share the result.
    if(s.actors)s.actors->visit([&](ObjectNode& node,const ObjectSimpleOwner136& owner){
        if(!node.parent||!owner.rotational()||!s.previousRoots.count(&node.root()))return;
        if(node.geometry||s.actors->child(node)||node.sibling||owner.camera())
            s.previousRotations.try_emplace(&node,node.relativeTransform());
    },RemoteActorWorld143::Traversal::Render);
    auto* camera=p?p->controlState().selectedCamera:nullptr;
    if(camera&&s.drawingInfantry(*p,*camera))
        s.renderBatch.emplace(Impl::InfantryRenderBatch{control,camera,control->worldTransform(),s.cameraRelative(*p,*camera)});
}
M4 RemoteGameWorld::displayTransform(ObjectNode& object)const{
    if(auto displayed=impl_->interpolatedHierarchy(object))return *displayed;
    return object.worldTransform();
}

RemoteInfantryView RemoteGameWorld::updateLocalInfantryView(float seconds,bool replay){
    if(impl_->actors)impl_->actors->weaponSelection.update(seconds);
    if(impl_->actors)impl_->actors->updateWorldVisuals(seconds);
    impl_->updateCarriedFlags();
    auto* local=localPlayer();
    if(!local||!impl_->actors)return {};
    const auto& control=local->controlState();
    // Setup::updateStandard 0x8c73a0..0x8c744c dispatches the selected
    // camera against this local human's render view. FreeCamera has a no-op.
    auto* playerView=local->renderView();
    auto* holder=control.controlled&&control.selectedCamera?impl_->actors->owner(*control.selectedCamera):nullptr;
    if(auto* camera=holder?holder->camera():nullptr;camera&&playerView&&!local->isRemote()&&!local->isAi()){
        std::optional<float> authored;
        for(auto* node=control.selectedCamera->parent;node;node=node->parent){
            if(!impl_->actors->directPlayerControl(*node))continue;
            const auto* def=impl_->actors->definitionFor(*node);
            authored=def&&def->pco?def->pco->vehicleFov:0.f;
            break;
        }
        float current=playerView->fieldOfView();
        originalCameraVehicleFov(authored,current,camera->savedVehicleFov,impl_->vehicleFovSet);
        if(current!=playerView->fieldOfView()){
            playerView->setFieldOfView(current);
            playerView->setPlayerDefinedFovEnabled(impl_->vehicleFovSet);
        }
    }
    RemoteInfantryView view;
    if(local->alive()&&control.controlled&&control.selectedCamera){
        const auto [root,relative]=impl_->infantryTransforms(*local,*control.selectedCamera,true);
        view=impl_->actors->updateInfantryView(*control.controlled,relative,seconds);
        view.renderRoot=root;
    }
    if(replay)impl_->replayBody.sample(*impl_->actors,view.soldier,seconds);
    if(playerView&&playerView->playerDefinedFovEnabled()&&!view.worldFieldOfView)
        view.worldFieldOfView=playerView->fieldOfView();
    return view;
}
std::optional<bool> RemoteGameWorld::environmentSoundEnabled()const{
    const auto* player=localPlayer();
    const auto* controlled=player?player->controlState().controlled:nullptr;
    if(!controlled)return {};
    const auto occupied=impl_->stationOccupants.find(player->controlState().controlled);
    if(occupied==impl_->stationOccupants.end())return true;
    auto* seat=occupied->second.attached?occupied->second.previous->parent:nullptr;
    const auto* definition=seat?impl_->actors->definitionFor(*seat):nullptr;
    return definition&&definition->seat&&(definition->seat->flags&8)!=0;
}
bool RemoteGameWorld::closedSeat()const{
    const auto* player=localPlayer();
    const auto* controlled=player?player->controlState().controlled:nullptr;
    if(!controlled)return false;
    const auto occupied=impl_->stationOccupants.find(player->controlState().controlled);
    if(occupied==impl_->stationOccupants.end())return false;
    auto* seat=occupied->second.attached?occupied->second.previous->parent:nullptr;
    const auto* definition=seat?impl_->actors->definitionFor(*seat):nullptr;
    return definition&&definition->seat&&(definition->seat->flags&8)==0;
}
std::vector<std::pair<uint32_t,simd::float3>> RemoteGameWorld::aircraftPositions()const{return vehiclePositions(2);}
std::vector<std::pair<uint32_t,simd::float3>> RemoteGameWorld::vehiclePositions(int category)const{
    std::vector<std::pair<uint32_t,simd::float3>> found;
    const auto* registry=impl_->actors?impl_->actors->registeredPlayerControls():nullptr;
    if(!registry)return found;
    for(const auto& registered:registry->objects()){
        auto& root=*registered.second;
        if(root.parent||(root.flags&1)||root.destroyed)continue;
        const auto* definition=impl_->actors->definitionFor(root);
        if(!definition||!definition->pco||definition->pco->vehicleCategory!=category)continue; // 0 land, 1 sea, 2 air
        found.push_back({registered.first,displayTransform(root).columns[3].xyz});
    }
    return found;
}
void RemoteGameWorld::finishLocalInfantryFrame(float seconds){
    auto* player=localPlayer();
    if(!player||!impl_->actors)return;
    auto* object=player->controlState().controlled;
    if(auto mounted=impl_->stationOccupants.find(object);mounted!=impl_->stationOccupants.end()){
        object=mounted->second.previous;
        auto* view=player->controlState().selectedCamera;
        auto* owner=view?impl_->actors->owner(*view):nullptr;
        if(!owner||!owner->camera()||owner->camera()->viewMode!=3)return;
    }
    if(!object||(object->flags&1))return;
    auto* holder=impl_->actors->owner(*object);
    auto* life=holder?holder->soldier():nullptr;
    if(life&&life->firstPerson&&life->explicitCameraShake)
        life->explicitCameraShake->cameraShakeTransform(life->cameraShakeTransform,seconds);
}
bool RemoteGameWorld::bindLocalHud(HudView& hud,const KitMenuProfile* kits)const{
    // This snapshot is painted repeatedly into the same caller-owned view.
    // Weapons, seats and availability belong to the current frame.
    hud={};
    const auto* player=localPlayer();if(!player||!player->alive()||!impl_->actors)return false;
    auto& actors=*impl_->actors;auto* station=player->controlState().controlled;
    if(!station||!actors.owner(*station))return false;
    const auto seat=impl_->stationOccupants.find(station);
    auto* soldier=seat==impl_->stationOccupants.end()?station:seat->second.previous;
    if(soldier&&actors.infantryHud(*soldier,hud)){
        if(kits){
            const auto* kit=actors.definitionFor(*actors.soldierLife(*soldier)->equippedKit);
            const auto name=canonical(kit->name);
            for(const auto& team:kits->teams){
                for(const auto& value:team.second)if(value.second.objectTemplate==name){hud.heldKit=&value.second;break;}
                if(hud.heldKit)break;
            }
        }
    }else if(seat==impl_->stationOccupants.end())return false;
    else{hud.alive=player->alive();hud.team=player->team();hud.kit=-1;}
    hud.carriedFlagTeam=impl_->carriedFlagTeam(*player);
    if(const auto* ids=impl_->settings.levelObjectIdentities){
        SupplyHudPlayer target;
        target.alive=player->alive();target.team=player->team();target.soldier=soldier;target.controlled=station;
        target.controlledTemplate=canonical(actors.definitionFor(*station)->name);
        if(auto* life=soldier?actors.soldierLife(*soldier):nullptr)
            for(auto* item:life->weapons)if(item)if(const auto* gun=actors.owner(*item)->firearm())
                target.soldierAmmoTypes.push_back(gun->source.fire.ammoType);
        if(station!=soldier)if(auto* position=actors.owner(*station)->pco()){
            auto collect=[&](const ObjectPcoConstruction143& pco){
                for(auto* item:pco.weapons)if(auto* member=actors.owner(*item))
                    if(const auto* gun=member->firearm())target.vehicleAmmoTypes.push_back(gun->source.fire.ammoType);
            };
            if(station==&station->root()){
                for(const auto& entry:position->pcos)if(auto* member=actors.owner(*entry.second))
                    if(const auto* pco=member->pco())collect(*pco);
            }else collect(*position);
        }
        for(const auto& [id,depot]:ids->supplyDepots()){
            auto* owner=actors.owner(*depot);
            if(!owner&&impl_->settings.placedObjectOwner)owner=impl_->settings.placedObjectOwner(*depot);
            if(!owner||!owner->supplyDepot())continue;
            const auto available=originalSupplyHud(owner->supplyDepot()->stocks.definition(),*depot,target);
            hud.nearHealing|=available.heal;hud.nearAmmunition|=available.ammo;hud.nearRepair|=available.repair;
        }
    }
    hud.crosshairCameraMode=localCrosshairCameraMode();
    if(seat==impl_->stationOccupants.end()){impl_->engineHudStation=impl_->engineHudOwner=nullptr;return true;}

    const auto* entered=actors.owner(*station)->pco();
    if(!entered||!entered->field118||entered->player!=player)return false;
    const auto& spec=*actors.definitionFor(*station)->pco;
    // The Vehicle menu takes the first Engine in breadth-first child order.
    // An unheated first engine also ends the search (0x46c15c, 0x46b050).
    if(impl_->engineHudStation!=station&&(hud.recovery.kind==0||hud.recovery.kind>=4)){
        impl_->engineHudStation=station;impl_->engineHudOwner=nullptr;
        std::deque<ObjectNode*> pending{station};
        while(!pending.empty()){
            auto* n=pending.front();pending.pop_front();
            auto* part=actors.owner(*n);if(!part)continue;
            if(part->engine()){
                if(part->definition()->engine->heatIncrement>0)impl_->engineHudOwner=n;
                break;
            }
            if(!part->soldier()&&!part->definition()->effect)
                for(auto* child=actors.child(*n);child;child=child->sibling)pending.push_back(child);
        }
    }
    if(impl_->engineHudStation==station&&impl_->engineHudOwner){
        const auto& part=*actors.owner(*impl_->engineHudOwner);const auto& settings=*part.definition()->engine;
        const float value=part.engine()->state().heat;
        hud.recovery={settings.heatBarType,settings.inverseHeatBar?1.f-value:value};
    }
    hud.occupied=true;hud.hasSoldierWeapon=false;
    hud.crosshair={static_cast<CrosshairType>(spec.crosshairType),spec.crosshairIcon};
    hud.vehicleIcon=hud.vehicle.icon=spec.vehicleIcon;
    hud.vehicle.positionX=spec.vehicleIconPosition.x;
    hud.vehicle.positionY=spec.vehicleIconPosition.y;
    hud.vehicle.primaryAmmoIcon=spec.primaryAmmoIcon;
    hud.vehicle.secondaryAmmoIcon=spec.secondaryAmmoIcon;
    hud.vehicle.weaponIcons=spec.weaponIcons;
    hud.vehicle.primaryAmmoBar=spec.primaryAmmoBar;
    hud.vehicle.secondaryAmmoBar=spec.secondaryAmmoBar;
    hud.vehicle.hasTurretIcon=spec.hasTurretIcon;
    for(auto* child:entered->weapons){
        if(child->templateClass!=0x9494)continue;
        auto* mounted=actors.owner(*child);
        auto* weapon=mounted->firearm();
        if(!weapon)continue;
        const auto& definition=weapon->source.fire;
        auto& sample=hud.weapons.emplace_back();
        sample.templateName=mounted->definition()->name;
        const auto& rounds=weapon->linked?weapon->linked->magazines:weapon->magazines;
        sample.readMagazines(rounds,definition.magazineSize,definition.magazines);
        // FireArmsNetworkable replicates magazine contents. The firing and
        // heat timers belong to local weapon simulation.
        const auto& timer=weapon->timerOwner();
        sample.hasFiringTimers=bool(timer.mountedPrediction);sample.deviation=weapon->deviation;
        if(timer.mountedPrediction){
            sample.fireRemaining=timer.fireRemaining;sample.reloadRemaining=timer.reloadRemaining;
            sample.firePeriod=timer.firePeriod;sample.reloadTime=timer.source.fire.reloadTime;
            sample.heat=timer.mountedPrediction->heat();
        }
    }
    hud.crosshairDeviation=originalMountedCrosshairDeviation(hud.weapons);
    auto* root=actors.owner(station->root());
    // updateHud queries the entered station's Armor before the root's.
    auto* armor=actors.owner(*station)->directArmorState();
    if(!armor&&root)armor=root->directArmorState();
    if(armor){
        hud.vehicleHitPoints=armor->hitpoints;hud.vehicleMaxHitPoints=armor->maxHitpoints;
        hud.vehicleCriticalDamage=armor->parameters.criticalDamage;
    }
    if(root&&root->pco())for(const auto& [id,node]:root->pco()->pcos){
        const auto* pco=actors.owner(*node)->pco();
        const auto xy=actors.definitionFor(*node)->pco->vehicleIconPosition;
        const auto* who=pco->field118?static_cast<const PlayerConstruction*>(pco->player):nullptr;
        hud.seats.push_back({id,xy.x,xy.y,pco->field118,who!=nullptr,who==player,
            who&&who->team()==player->team(),who?menuByteStringUTF8(who->identity().name()):std::string{},
            who?who->identity().id():-1});
    }
    return true;
}
void RemoteGameWorld::presentScore(const net::ServerScoreMessageEvent& event,ConquestCaptureMessages& hud,const MenuLexicon& lexicon)const{
    auto* scorer=player(event.playerId);
    if(!scorer)return;
    const auto name=menuByteStringUTF8(scorer->identity().name());
    if(event.reason==4)hud.death(name,lexicon,scorer==localPlayer());
    if(event.reason==7&&scorer==localPlayer())hud.clearLocalKill();
    if(!event.detail)return;
    auto* victim=player(event.detail->otherPlayerId);
    if(event.reason==6){
        hud.kill(name,{},scorer->team(),true,{},lexicon,victim&&victim==localPlayer());
    }else if(event.reason==3&&victim){
        const auto weapon=impl_->templates.find(event.detail->objectTemplateId);
        hud.kill(name,menuByteStringUTF8(victim->identity().name()),scorer->team(),false,
            weapon?weapon->name:std::string{},lexicon,victim==localPlayer());
    }
}
std::array<int,5> RemoteGameWorld::kitClassCounts()const{
    const auto* local=localPlayer();if(!local)return {};
    std::vector<KitClassParticipant> roster;
    for(const auto* player:impl_->players.players()){
        auto* primary=player->identity().defaultVehicle();
        const auto* soldier=primary?soldierLife(*primary):nullptr;
        if(soldier)roster.push_back({player->identity().id(),player->team(),soldier->kitId,true});
    }
    return originalKitClassCounts(local->identity().id(),local->team(),roster);
}
PlayerScoreState RemoteGameWorld::receivedPlayerScores(std::array<ScoreboardTeam,3>* teams)const{
    const auto& s=*impl_;
    PlayerScoreState scores;
    for(const auto* player:s.players.players()){
        if(player->team()!=1&&player->team()!=2)continue;
        if(teams)++(*teams)[player->team()].players;
        if(player->isRemote()&&!player->isAi()&&!player->isConnected())continue;
        const auto& identity=player->identity();
        scores.addPlayer(identity.id(),menuByteStringUTF8(identity.name()),player->team(),player->connectedTime());
        const auto received=player->replicatedState();
        auto& totals=scores.player(identity.id())->current;totals.total=received.score;
        std::copy(received.scoreCounters.begin(),received.scoreCounters.end(),totals.count.begin());
    }
    return scores;
}
void RemoteGameWorld::bindDebriefingPlayers(SpawnMenuView& state,const std::string& alliedFlag,const std::string& axisFlag)const{
    bindNetworkDebriefingPlayers(state,receivedPlayerScores(nullptr),alliedFlag,axisFlag,[&](int id){
        return int(impl_->players.findId(id)->replicatedState().ping);
    });
}
void RemoteGameWorld::bindScoreboard(SpawnMenuView& view)const{
    const auto& s=*impl_;
    demand(s.settings.scores,"Remote scoreboard requires the level's score manager");
    std::array<ScoreboardTeam,3> teams{};
    for(unsigned team:{1u,2u})teams[team].current=s.settings.scores->team(team).current;
    const auto scores=receivedPlayerScores(&teams);
    bindPlayerScoreboard(view,scores,[&](int id)->std::optional<ScoreboardParticipant>{
        const auto* player=s.players.findId(id);if(!player)return {};
        auto* object=player->identity().defaultVehicle();
        // paintScoreboard reads BFSoldier +250 only on a soldier default.
        // An unequipped/non-soldier default follows the original zero branch.
        const auto* life=object?soldierLife(*object):nullptr;
        const int kit=life?life->kitId:0;
        return ScoreboardParticipant{player->team(),kit,player->isAi(),player->alive(),
            player==s.players.localHumanPlayer(),player->replicatedState().ping};
    },&teams);
}
PlayerConstruction* RemoteGameWorld::localPlayer()const{return impl_->players.localHumanPlayer();}
int RemoteGameWorld::observerKitType()const{
    const auto* viewer=localPlayer();auto* actor=viewer?viewer->controlState().controlled:nullptr;
    if(!actor||!impl_->actors)return -1;
    const auto* life=soldierLife(*actor);
    const auto* kit=life&&life->equippedKit?impl_->actors->definitionFor(*life->equippedKit):nullptr;
    return kit&&kit->kit?kit->kit->type:-1;
}
GameplayMapPlayer RemoteGameWorld::localMapPlayer(bool collectMarkers)const{
    GameplayMapPlayer map;
    const auto* player=localPlayer();
    if(!player)return map;
    map.team=player->team();map.alive=player->alive();
    map.carriedFlagTeam=impl_->carriedFlagTeam(*player);
    auto* control=player->controlState().controlled;
    if(!control)return map;
    map.hasControlObject=true;map.pose=control->worldTransform();
    map.onFoot=soldierLife(*control)!=nullptr;
    map.kitType=observerKitType();
    if(collectMarkers&&impl_->actors&&map.team>0)for(const auto& entry:impl_->network.objects()){
        auto* node=entry.second;
        if(!node||node->templateClass!=0x9495||node->parent||(node->flags&1))continue;
        const auto* owner=impl_->actors->owner(*node);
        const auto* life=owner?owner->projectile():nullptr;
        if(!life||!life->active||life->ended||life->team!=unsigned(map.team))continue;
        const auto* def=impl_->actors->definitionFor(*node);
        if(def&&def->projectile&&def->projectile->addToProjectileList&&def->projectile->projectileType==1)
            map.friendlyMines.push_back(node->worldPosition());
    }
    if(!impl_->stationOccupants.count(control))return map;
    const auto* entered=impl_->actors->definitionFor(*control);
    auto& root=control->root();
    const auto* definition=impl_->actors->definitionFor(root);
    if(entered&&entered->pco)map.submarinePosition=entered->pco->submarinePosition;
    if(definition&&definition->pco){
        map.vehicleIcon=definition->pco->minimapIcon;
        map.vehicleIconSize=definition->pco->minimapIconSize;
        map.vehicleIconPose=root.worldTransform();
        if(const auto* pco=impl_->actors->directPlayerControl(root))
            if(const auto* crew=impl_->mapVehicleOccupant(*pco))map.vehicleIconPlayer=crew->identity().id();
    }
    return map;
}
std::vector<PlayerNameTagSubject> RemoteGameWorld::nameTagSubjects()const{
    std::vector<PlayerNameTagSubject> result;
    const auto* local=localPlayer();
    if(!local||!impl_->actors)return result;
    const int kit=observerKitType();
    for(const auto* player:impl_->players.players()){
        auto* object=player->controlState().controlled;
        if(player==local||!player->alive()||!object||(object->flags&1))continue;
        const auto* definition=impl_->actors->definitionFor(*object);
        if(!definition)continue;
        V3 offset{};
        if(definition->soldierSkeleton)offset=definition->soldierSkeleton->nameTagOffset;
        else if(definition->pco)offset=definition->pco->nameTagOffset;
        result.push_back({player->identity().id(),player->team(),object,offset,player->identity().name(),
                          impl_->carriedFlagTeam(*player)!=0});
        const bool infantry=bool(definition->soldierSkeleton);
        if(player->team()!=local->team()||kit!=(infantry?3:4))continue;
        auto* member=impl_->actors->owner(*object);
        auto* armor=member?member->directArmorState():nullptr;
        if(!armor&&!infantry)if(auto* root=impl_->actors->owner(object->root()))armor=root->directArmorState();
        if(armor)result.back().conditionPercent=originalTagCondition(kit,true,infantry,
            armor->hitpoints,armor->maxHitpoints,armor->parameters.criticalDamage);
    }
    return result;
}
std::vector<GameplayMapInfantry> RemoteGameWorld::friendlyMapInfantry()const{
    std::vector<GameplayMapInfantry> infantry;
    const auto* local=localPlayer();
    if(!local||!impl_->actors)return infantry;
    for(const auto* player:impl_->players.players()){
        if(player==local||!player->alive())continue;
        const int flagTeam=impl_->carriedFlagTeam(*player);
        if(!flagTeam&&player->team()!=local->team())continue;
        auto* object=player->controlState().controlled;
        if(flagTeam&&player->identity().defaultVehicle())object=player->identity().defaultVehicle();
        if(!object||player->identity().defaultVehicle()!=object||!soldierLife(*object))continue;
        auto* armor=impl_->actors->owner(*object)->directArmorState();
        if(armor&&armor->hitpoints==0)continue;
        infantry.push_back({player->team(),object->worldTransform(),player->identity().id(),flagTeam});
    }
    return infantry;
}
std::vector<GameplayMapVehicle> RemoteGameWorld::mapVehicles(const GameplayMapPlayer& observer)const{
    std::vector<GameplayMapVehicle> vehicles;
    const auto* local=localPlayer();
    const auto* registry=impl_->actors?impl_->actors->registeredPlayerControls():nullptr;
    if(!local||!registry||!observer.hasControlObject)return vehicles;
    const auto localControl=local->controlState().controlled;
    const auto localRoot=impl_->stationOccupants.count(localControl)?&localControl->root():nullptr;
    for(const auto& registered:registry->objects()){
        auto& root=*registered.second;
        if(root.parent||&root==localRoot||(root.flags&1)||root.destroyed)continue;
        auto* owner=impl_->actors->owner(root);
        const auto* pco=owner?owner->pco():nullptr;
        if(!pco||owner->soldier())continue;
        const auto* armor=owner->directArmorState();
        if(!armor||!(armor->hitpoints>0))continue;
        GameplayMapVehicle vehicle;
        vehicle.pose=root.worldTransform();vehicle.flags=root.flags;
        vehicle.destroyed=root.destroyed;vehicle.hitPoints=armor->hitpoints;
        vehicle.icon=owner->definition()->pco->minimapIcon;vehicle.iconSize=owner->definition()->pco->minimapIconSize;
        vehicle.menuVisibleForTeam=owner->networkByte().value_or(0);
        if(const auto* crew=impl_->mapVehicleOccupant(*pco)){
            vehicle.occupied=true;vehicle.iconPlayer=crew->identity().id();
            if(crew->controlState().controlled!=crew->identity().defaultVehicle())vehicle.remoteOccupantTeam=crew->team();
        }
        if(vehicle.remoteOccupantTeam==local->team()||originalEmptyVehicleMapAdmission(observer,vehicle))
            vehicles.push_back(std::move(vehicle));
    }
    return vehicles;
}
bool RemoteGameWorld::updateMapControlPoints(SpawnMapProfile& map,const ObjectIdentityRegistry& identities)const{
    map.controlPoints.clear();
    if(!impl_->actors)return false;
    ConquestPlayer observer;
    if(const auto* player=localPlayer();player&&player->alive()){
        if(auto* controlled=player->controlState().controlled)
            observer={player->identity().id(),player->team(),true,controlled->worldPosition()};
    }
    bool nearFlag=false;
    for(auto id:identities.controlPointIds()){
        auto* object=identities.registeredObject(id);
        if(!object||object->destroyed)continue;
        const auto* owner=impl_->actors->owner(*object);
        const auto* live=owner?owner->controlPoint():nullptr;
        if(!live)continue;
        const auto& spec=*owner->definition()->controlPoint;
        SpawnMapControlPoint point;
        point.name=owner->definition()->name;point.label=spec.label;
        point.group=spec.spawnGroup;point.controlPointIndex=live->index;
        point.position=object->worldPosition();point.team=live->team;
        point.takeable=!spec.unableToChangeTeam;
        point.icon=map.controlPointIcon(point.team,point.takeable);
        nearFlag=nearFlag||conquestNearControlPoint(observer,spec,point.team,point.position);
        map.controlPoints.push_back(std::move(point));
    }
    // MenuMapNode::onPaint 0x557d24..0x558160 enumerates enabled flags
    // separately. A held, disabled item is represented by its carrier above.
    for(auto id:identities.flagIds()){
        auto* object=identities.registeredObject(id);
        if(!object||object->destroyed||(object->flags&1))continue;
        const auto* owner=impl_->actors->owner(*object);
        if(!owner||!owner->definition()->flag)continue;
        const auto& flag=*owner->definition()->flag;
        const auto team=map.teams.find(flag.itemTeam);
        if(team==map.teams.end())continue;
        const auto position=object->worldPosition();
        map.controlPoints.push_back({owner->definition()->name,{},team->second.teamFlagIcon,position,
                                     flag.itemTeam,-1,true,SIZE_MAX});
        if(observer.alive&&observer.team!=flag.itemTeam&&flag.radius&&
           simd::distance(observer.controlledPosition,position)<=*flag.radius)nearFlag=true;
    }
    return nearFlag;
}
int RemoteGameWorld::localCrosshairCameraMode()const{
    const auto map=controlMap();
    if(map!=RemoteControlMap::Infantry&&map!=RemoteControlMap::LandSea&&map!=RemoteControlMap::Air)return -1;
    const auto* player=localPlayer();
    auto* selected=player->controlState().selectedCamera;
    auto* owner=selected?impl_->actors->owner(*selected):nullptr;
    auto* station=owner?owner->camera():nullptr;
    return station?station->viewMode:-1;
}
bool RemoteGameWorld::localCameraShowsCrosshair()const{
    const int mode=localCrosshairCameraMode();
    return mode==0||mode==3;
}
std::optional<int> RemoteGameWorld::occupiedVehicleCategory()const{
    auto* player=localPlayer();
    auto* node=player?player->controlState().controlled:nullptr;
    const auto* definition=node&&impl_->actors?impl_->actors->definitionFor(*node):nullptr;
    if(definition&&definition->pco)return definition->pco->vehicleCategory;
    return {};
}
RemoteControlMap RemoteGameWorld::controlMap()const{
    auto* player=localPlayer();
    if(!player||!player->controlState().controlled)return RemoteControlMap::None;
    auto* object=player->controlState().controlled;
    if(impl_->freeCamera(*object))return RemoteControlMap::Camera;
    const auto* def=impl_->actors?impl_->actors->definitionFor(*object):nullptr;
    if(!def)return RemoteControlMap::None;
    if(canonical(def->type)=="bfsoldier")return RemoteControlMap::Infantry;
    if(def->pco){
        if(def->pco->vehicleCategory<=1)return RemoteControlMap::LandSea;
        if(def->pco->vehicleCategory==2)return RemoteControlMap::Air;
    }
    return RemoteControlMap::None;
}
PlayerConstruction* RemoteGameWorld::player(uint8_t id)const{return impl_->players.findId(id);}
ObjectFreeCameraOwner* RemoteGameWorld::camera(uint16_t id)const{return impl_->camera(id);}
const PlayerNetworkRegistration& RemoteGameWorld::network()const{return impl_->network;}
std::optional<uint8_t> RemoteGameWorld::takeCreatedLocalPlayer(){auto result=impl_->localCreated;impl_->localCreated.reset();return result;}
std::pair<M4,M4> RemoteGameWorld::displayAnchor(ObjectNode& object)const{return impl_->displayAnchor(object);}
bool RemoteGameWorld::cameraTransform(simd::float4x4& pose,float seconds,bool forDrawing,std::pair<M4,M4>* anchor)const{
    auto* local=localPlayer();if(!local||!local->controlState().selectedCamera)return false;
    auto& camera=*local->controlState().selectedCamera;
    pose=forDrawing?displayTransform(camera):camera.worldTransform();
    auto* holder=impl_->actors?impl_->actors->owner(camera):nullptr;
    auto* station=holder?holder->camera():nullptr;
    if(!station)return true;
    auto cockpit=pose;
    // The same cockpit pose as {what it hangs on, its place there}: drawing uses it to keep the hands and
    // the cockpit steady on a large map. Only reported when the camera is this cockpit pose.
    auto hung=anchor&&forDrawing?impl_->displayAnchor(camera):std::pair<M4,M4>{};
    auto offset=matrix_identity_float4x4;
    if(auto* controlled=local->controlState().controlled){
        const auto mounted=impl_->stationOccupants.find(controlled);
        if(mounted!=impl_->stationOccupants.end()&&mounted->second.previous&&station->viewMode==3){
            auto& soldier=*mounted->second.previous;
            if(auto* owner=impl_->actors->owner(soldier);owner&&owner->soldier()){
                auto* life=owner->soldier();
                const auto* definition=impl_->actors->definitionFor(*controlled);
                life->updateMountedCameraShake(definition->pco->vehicleCameraShake,(soldier.flags&1)!=0,seconds);
                offset=life->cameraShakeTransform;
            }
        }else if(auto* life=impl_->actors->soldierLife(*controlled);life&&life->firstPerson){
            if(camera.parent==controlled&&!controlled->parent){
                const auto [root,relative]=impl_->infantryTransforms(*local,camera,forDrawing);
                cockpit=originalMatrixMultiply(relative,root);hung={root,relative};
            }
            offset=life->cameraShakeTransform;
        }
    }
    if(station->outsideHud)offset.columns[3].xyz+=station->definition->outsideHudOffset;
    cockpit=originalMatrixMultiply(offset,cockpit);hung.second=originalMatrixMultiply(offset,hung.second);
    // RenderSetup interpolates the controlled hierarchy through 0x5c5d4c
    // before Camera::getTransformation receives the frame time at 0x5c5de4.
    // Chase, flyby and trace read distinct root, parent or target transforms.
    if(forDrawing&&seconds>0)
        pose=impl_->actors->stationCameraTransform(camera,pose,cockpit,seconds,[this](ObjectNode& object){return displayTransform(object);});
    else pose=impl_->actors->stationCameraTransform(camera,pose,cockpit,seconds);
    if(anchor&&forDrawing&&simd_equal(pose,cockpit))*anchor=hung;
    return true;
}
std::optional<int32_t> RemoteGameWorld::lastConfirmedInput()const{return impl_->confirmedInput;}
bool RemoteGameWorld::databaseReady()const{
    const auto& s=*impl_;if(!s.database||!s.unresolvedObjects.empty()||!s.unresolvedPlayers.empty())return false;
    const auto spawn=s.network.descriptors().find(s.database->spawnPointManagerId);
    const auto score=s.network.descriptors().find(s.database->scoreManagerId);
    return spawn!=s.network.descriptors().end()&&score!=s.network.descriptors().end()&&
        spawn->second->rootNetworkable().manager()==s.settings.spawnPoints&&score->second->rootNetworkable().manager()==s.settings.scores&&
        s.settings.spawnPoints->initialized()&&s.settings.scores->initialized();
}
std::optional<net::EncodedStartupReply> RemoteGameWorld::requestSpawn(PlayerConstruction& player,int group)const{
    if(&player!=impl_->players.localHumanPlayer()||group==0)return std::nullopt;
    return net::serializeSpawnRequest(uint8_t(group),uint8_t(player.kit()));
}
net::EncodedStartupReply RemoteGameWorld::requestKit(uint8_t kit)const{
    // GameClient40e3c0 ignores its player argument and forwards this request;
    // there is no local kit-field write here.
    return net::serializeChangeKitRequest(kit);
}
}
