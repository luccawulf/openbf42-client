// SPDX-License-Identifier: GPL-3.0-or-later
#include "remote_actor_world143.hpp"
#include "remote_game_world.hpp"
#include "object_engine149.hpp"
#include "object_soldier151.hpp"
#include "object_firearm_life151.hpp"
#include "soldier_look.hpp"
#include "soldier_parachute.hpp"
#include "object_kit151.hpp"
#include "soldier_motion.hpp"
#include "soldier_stance.hpp"
#include "object_rotational149.hpp"
#include "object_spring151.hpp"
#include "soldier_model.hpp"
#include "soldier_body_presentation.hpp"
#include "soldier_mounted_ik.hpp"
#include "object_animated_template150.hpp"
#include "object_initialization.hpp"
#include "vehicle_sonar.hpp"
#include "object_response_dynamic140.hpp"
#include "scene.hpp"
#include "vehicle_seat.hpp"
#include "object_distance_lod.hpp"
namespace bf {
// performHandleUpdate, 0x417d20. The possessed tree is updated after
// player input, independently of the ObjectManager frequency-zero pass.
void RemoteActorWorld143::updateControlledObject(ObjectNode& node,ObjectNode* occupant,float seconds,bool replayTurrets){
    if(node.flags&0x1000){
        if(!replayTurrets||node.templateClass==0x947d||node.templateClass==0x9493)world_->dispatchObjectUpdate(node,seconds,replayTurrets?4:0);
        if(auto* part=owner(node);!replayTurrets&&node.parent&&part&&part->engine()){
            if(auto* drive=std::get_if<CarEngine>(&part->engine()->drive))drive->updateControls(seconds);
        }
        if(occupant&&soldierLife(*occupant))world_->dispatchObjectUpdate(*occupant,seconds,0);
    }
    for(auto* part=child(node);part;part=part->sibling){
        if(!(part->flags&1)&&part->templateClass!=0xc4c2&&part->templateClass!=0x9493)
            updateControlledObject(*part,nullptr,seconds,replayTurrets);
    }
}
void RemoteActorWorld143::separatePlayerPhysics(ObjectNode& node,bool separate){
    auto* composite=owner(node);demand(composite,"Remote control requires its constructed physics owner");
    if(auto* dynamic=composite->dynamicPhysics())dynamic->separateUpdate=separate;
    if(auto* point=composite->pointPhysics())point->separateUpdate=separate;
    node.updateFrequencyType=separate?10:0;
    for(auto* c=child(node);c;c=c->sibling)
        if(c->templateClass!=0x948b&&!directPlayerControl(*c))separatePlayerPhysics(*c,separate);
}
namespace {
VehicleCameraFrameHistory& cameraHistory(ObjectStationCamera150& camera){
    if(!camera.viewHistory)camera.viewHistory=std::make_shared<VehicleCameraFrameHistory>();
    return *camera.viewHistory;
}
void selectStationLod(RemoteActorWorld143& actors,ObjectNode& camera,const CollisionTraversalContext& traversal,bool inside){
    for(auto* station=camera.parent;station;station=station->parent)if(auto* pco=actors.directPlayerControl(*station)){
        const auto* player=static_cast<PlayerConstruction*>(pco->player);
        if(!player||(!player->isRemote()&&!player->isAi()))originalSelectCameraLod(*station,traversal,inside);
        return;
    }
}
}
void RemoteActorWorld143::clearTemporaryCamera(ObjectNode& object){
    auto* camera=owner(object)->camera();
    if(camera->temporaryTime==-1)return;
    camera->externalTransform=camera->savedExternalTransform;
    stationViewMode(object,3,false)();
    camera->temporaryTime=-1;
}
std::function<void()> RemoteActorWorld143::stationViewMode(ObjectNode& node,int requested,bool outside,ObjectNode* rider){
    auto* composite=owner(node);auto* camera=composite?composite->camera():nullptr;
    if(!camera)return {};
    const int mode=requested==0?3:requested;
    const auto& d=*camera->definition;
    bool allowed=false;
    switch(mode){
        case 3:allowed=d.inside;break;
        case 12:allowed=d.chase;break;
        case 13:allowed=d.frontChase;break;
        case 14:allowed=d.flyBy;break;
        case 16:allowed=d.trace;break;
        case 17:allowed=d.externTrace;break;
    }
    if(!allowed)return []{};
    return [this,&node,camera,outside,mode,rider]{
        selectStationLod(*this,node,traversal_,mode==3);
        if(mode==3)camera->outsideHud=outside;
        if(mode==16){
            demand(node.parent,"A trace camera requires its authored parent");
            auto& history=cameraHistory(*camera);history.lastTraceEye=node.worldPosition();
            history.targetLook=history.lastTraceEye+node.parent->worldTransform().columns[2].xyz*20.f;
        }
        if(mode==17){
            const auto& external=camera->externalTransform;
            if(simd_all(external.columns[3].xyz==V3{0,0,0}))return;
            cameraHistory(*camera).targetLook=external.columns[3].xyz+external.columns[2].xyz*20.f;
        }
        camera->previousViewMode=camera->viewMode;camera->viewMode=mode;
        if(camera->previousViewMode==mode)return;
        if(rider&&soldierLife(*rider))soldierView(*rider,mode==3);
        if(node.parent&&node.parent!=rider&&soldierLife(*node.parent))soldierView(*node.parent,mode==3);
    };
}
simd::float4x4 RemoteActorWorld143::stationCameraTransform(ObjectNode& node,const M4& base,const M4& cockpit,float seconds,
    const std::function<M4(ObjectNode&)>& displayed)const{
    auto& camera=*owner(node)->camera();
    // An occupied vehicle camera retains its last rendered delta even when the
    // rider's after-render animation advances before an audio/aim read.
    if(!seconds&&camera.viewMode==3&&(!camera.viewHistory||!camera.viewHistory->ready||soldierLife(node.root())))return cockpit;
    auto& history=cameraHistory(camera);
    if(!seconds&&!history.ready)return base;
    auto& root=node.root();
    const auto transform=[&](ObjectNode& object){return displayed?displayed(object):object.worldTransform();};
    const auto mode=VehicleCameraMode(camera.viewMode);
    V3 velocity={0,0,0};
    float radius=0,water=0;
    if(mode==VehicleCameraMode::Chase||mode==VehicleCameraMode::Front||mode==VehicleCameraMode::Flyby){
        radius=root.boundingRadius(traversal_);
        if(auto* rootOwner=owner(root)){
            if(auto* physics=rootOwner->dynamicPhysics())velocity=physics->linear.velocity;
            else if(auto* point=rootOwner->pointPhysics())velocity=point->linear.velocity;
        }
        if(mode==VehicleCameraMode::Flyby){
            demand(bool(waterLevel_),"Flyby camera requires the loaded water level");
            water=waterLevel_();
        }
    }
    const auto ground=[this](float x,float z){
        demand(bool(dropTerrain_),"External camera requires the loaded terrain");
        return dropTerrain_(x,z).first;
    };
    std::optional<V3> target;
    if(seconds>0&&(mode==VehicleCameraMode::Trace||mode==VehicleCameraMode::Target)){
        if(camera.localTraceProjectile){
            const auto& position=owner(node)->projectileServices().localProjectilePosition;
            if(position)target=position(*camera.localTraceProjectile);
        }else{
            const auto& grid=world_->collisionObjects();
            const auto found=grid.find(camera.traceObjectId);
            if(found!=grid.end())target=transform(*found->second->object->owner).columns[3].xyz;
        }
    }
    return history.transformation(mode,seconds,base,cockpit,node.parent?transform(*node.parent):base,
        transform(root),velocity,radius,water,ground,camera.externalTransform,target);
}
void RemoteActorWorld143::soldierControlMessage(ObjectNode& node,int id,PlayerConstruction& player){
    if(node.templateClass==0x948b){personalCameraMessage(node,id,player);return;}
    auto* composite=owner(node);demand(composite,"Missing remote control message receiver");
    if(auto* station=composite->pco();station&&!composite->soldier()&&station->id!=player.identity().inputId())return;
    if(auto* station=composite->camera()){
        if(id==3){
            station->traceValid=false;station->viewMode=3;station->previousViewMode=3;station->outsideHud=false;
            if(station->viewHistory)station->viewHistory->reset();
            station->externalTransform=matrix_identity_float4x4;
            selectStationLod(*this,node,traversal_,false);
        }else if(id==2){
            if(!player.isRemote()&&!player.isAi()){
                station->traceValid=true;
                if(station->viewHistory)station->viewHistory->trace.clear();
            }
            clearTemporaryCamera(node);
            stationViewMode(node,3,false)();
        }
    }else if(auto* rotation=composite->rotational();rotation&&id==3)rotation->inputs={0,0,0};
    auto* motor=composite->engine();
    if(motor&&id==3)motor->state().clearInput();
    if(auto* spring=composite->spring();spring&&(id==2||id==3))spring->occupied=id==2;
    // Bundle forwards transition messages in the selected-child/sibling order.
    for(auto* c=child(node);c;c=c->sibling)soldierControlMessage(*c,id,player);
    // Engine::handleMessage 41778 calls RotationalBundle (including its
    // children) first. Each engine receives entry/exit regardless of whether
    // it declares an EngineNetworkable. PhysicsEngine::enterPush is empty.
    if(motor&&(id==4||id==5)){
        auto& drive=motor->state();
        drive.inputOccupied=id==4;
        if(id==5)drive.running=false;
        else if(!drive.disabled)drive.running=true;
    }
}
void RemoteActorWorld143::soldierView(ObjectNode& node,bool enable){
    auto* composite=owner(node);auto& soldier=*composite->soldier();
    const auto* player=static_cast<const PlayerConstruction*>(composite->pco()->player);
    if(node.flags&1)return;
    const bool first=enable&&player&&!player->isAi()&&!player->isRemote();
    // Entry can retain the first-person mode while parenting the body to a
    // SeatObject. The visible-part rule also tests that parent independently.
    if(first==soldier.firstPerson){
        if(first)updateSoldierVisibleSets(node);
        return;
    }
    const auto& data=*composite->definition()->soldierSkeleton;
    if(soldier.visual){
        soldier.visual->removePostAbsoluteTransforms();
        for(size_t i=0;i<soldier.visual->bones.size();++i)soldier.visual->bones[i].local=data.skeleton->bones[i].local;
        soldier.visual->transform();
    }
    for(auto& machine:soldier.stateMachines)if(machine)machine->reset(machine->current);
    soldier.verticalLook=soldier.horizontalLook=0;soldier.firstPerson=first;soldier.sampledFirstPerson=false;
    if(!first){node.updateFlags(2,0);node.updateFlags(0,1);}
    for(auto* level=&node;level;level=child(*level))for(auto* member=level;member;member=member->sibling)
        if(member->templateClass==0x94a3||member->templateClass==0x94bc)member->updateFlags(first?1:0,first?0:1);
    updateSoldierVisibleSets(node);
}
void RemoteActorWorld143::updateSoldierVisibleSets(ObjectNode& node){
    auto* object=owner(node);auto& soldier=*object->soldier();const auto& data=*object->definition()->soldierSkeleton;
    const bool first=soldier.firstPerson;
    demand(managerCameraPosition_&&renderView_,"Soldier LOD needs its manager camera and render view");
    const auto fov=renderView_();demand(bool(fov),"Soldier LOD needs the render view's field of view");
    const auto v=node.worldPosition()-managerCameraPosition_();
    const float d=std::sqrt(std::fma(v.z,v.z,std::fma(v.x,v.x,v.y*v.y)));
    soldier.lodDistance=d*fov();soldier.lodFraction=std::clamp(soldier.lodDistance/data.lodDistance,0.f,1.f);
    if(soldier.parachute&&(soldier.stateBits&0x10))soldier.parachute->updateFlags(first?0:2,first?2:0);
    unsigned ordinal=0;
    for(auto* c=child(node);c;c=c->sibling,++ordinal){
        if(c==soldier.parachute)continue;
        if(owner(*c)->definition()->simplePhysicsFlags&0x20){
            const bool castShadow=!node.parent&&!first;c->updateFlags(castShadow?0x80:0,castShadow?0:0x80);
        }
        if(ordinal<data.parts.size()){
            SoldierVisualPart part;part.firstPerson=data.parts[ordinal].firstPerson;part.lodValue=data.parts[ordinal].lod;
            const bool visible=soldierVisualPartVisible(part,first,node.parent!=nullptr,soldier.lodFraction);
            c->updateFlags(visible?0x80000:1,visible?1:0);
        }
    }
}
std::array<float,3> RemoteActorWorld143::applyInfantryAnimationInput(ObjectNode& node,const AiPlayerInput& input,float seconds,bool correctionReplay){
    auto* holder=owner(node);auto& life=*holder->soldier();
    const auto& data=*holder->definition()->soldierSkeleton;
    auto& lower=life.stateMachines[0];auto& upper=life.stateMachines[1];
    constexpr std::array<float,3> neutral={1,1,1};
    if(!lower||!upper||!data.animations)return neutral;
    const auto flags=lower->flags();
    AnimationInput animation{input.values,input.enabled};
    const float forward=(life.stateBits&0x10)?0.f:input.get(3);
    const float strafe=(life.stateBits&0x10)?0.f:input.get(0);
    // handlePlayerInput reads last tick's signed movement bytes before writing this tick's.
    SoldierMotion{int8_t(life.motionBytes>>8),int8_t(life.motionBytes)}.filterAnimationInput(animation);
    // 0xd78b4 checks the fall speed before querying terrain or changing either ASM.
    const auto* physics=holder->dynamicPhysics();
    if(!node.parent&&physics&&!(life.stateBits&0x10)&&physics->linear.velocity.y< -8.f&&
        lower->name()!="Lb_ParachuteFall"&&dropTerrain_){
        const bool inhibited=std::any_of(life.wornParts.begin(),life.wornParts.end(),[&](const auto& part){
            const auto* attached=owner(*part.object);
            return attached&&attached->definition()->kitPart&&attached->definition()->kitPart->overrideAirMovementInhibitations;
        });
        const auto p=node.worldPosition();
        if(soldierStartsParachuteFall(false,false,inhibited,physics->linear.velocity.y,p.y-dropTerrain_(p.x,p.z).first))
            holder->selectSoldierParachutePose("ParachuteFall");
    }
    auto* item=life.field3c8<life.inventory.size()?life.inventory[life.field3c8]:nullptr;
    auto* hand=item?owner(*item)->firearm():nullptr;
    bool itemReady=false;
    if(hand){
        auto& timer=hand->timerOwner();
        const HandWeaponAnimationInput firing{hand->enabled,hand->source.hand.fireOnce,hand->primaryLatched,
            hand->alternateLatched,hand->delayedFirePending,hand->magazines.empty()?0:hand->magazines.front(),
            timer.fireRemaining,hand->firePeriod,timer.ejectRemaining,timer.reloadRemaining,timer.overheatRemaining,
            hand->fireDelay,hand->source.fire.fireDelay};
        itemReady=firing.readyForStance();
        if((item->flags&1)||!firing.primaryAnimation())animation.set(8,0);
        if((item->flags&1)||!firing.alternateAnimation())animation.set(23,0);
    }else{
        animation.set(8,0);animation.set(23,0);
    }
    // handlePlayerInput 0xd7bd0..0xd7c00 is distinct from hide-expiry
    // selection. It follows the current item's firing-animation predicates
    // and also handles a server correction that leaves an enabled item empty.
    if(hand&&hand->source.hand.changeWeaponWhenEmpty&&hand->totalAmmo()==0)
        selectBestLoadedWeapon(node);
    const bool falling=lower->name()=="Lb_ParachuteFall";
    auto stance=[&](const char* name){
        if(!name)return;
        const int state=data.animations->find(name);
        if(state>=0)lower->setCurrent(state);
        if(life.firstPerson&&!itemReady)return;
        const int upperState=data.animations->find(std::string("Ub_")+(name+3));
        if(upperState>=0)upper->setCurrent(upperState);
    };
    stance(soldierCrouchState(animation.get(29),flags,life.stateBits,false,falling));
    const float scale=lower->current>=0?data.animations->states.at(lower->current).movement[0]:1.f;
    stance(soldierProneState(animation.get(28),flags,life.stateBits,false,falling,forward,scale));
    // The replay byte at +0x5a9 skips the general ASM transitions (0xd8250).
    // The explicit crouch and prone selections above still run for pending input.
    if(correctionReplay)return neutral;
    if(!(life.stateBits&0x40)||(flags&8))animation.set(9,0);
    if(data.turnAngles&&data.pointAngles){
        const auto turn=*data.turnAngles,point=*data.pointAngles;
        SoldierLook look{life.verticalLook,life.horizontalLook};
        look.beforeTransitions(sanitizeSoldierLookAxis(input.get(4)),forward,strafe,input.get(8),
            seconds,simulationFps_,{turn.x,turn.y,point.x,point.y},animation);
    }
    const auto scales=lower->checkTransitions(animation,life.animationRandom);
    upper->checkTransitions(animation,life.animationRandom);
    return scales.value_or(neutral);
}
void RemoteActorWorld143::updateHeldModel(ObjectNode& item,const SkeletalPose& pose,float seconds){
    auto* model=owner(item);
    if(!model->definition()->animated)return;
    const int hand=pose.find("Bip01 R Hand");
    if(hand>=0)model->bindHandheldToHand(pose.world.at(size_t(hand)));
    if(item.flags&0x2000)item.updateFlags(0,0x2000);
    model->animatedVisualUpdate(seconds);
}
void RemoteActorWorld143::updateMountedHands(ObjectNode& producer,const ObjectAnimatedTemplate150& data){
    // AnimatedBundle::updateIk 0xc5874. The nearest PCO owns the player,
    // including when the target objects are several branches below a hull.
    for(auto* parent=&producer;parent;parent=parent->parent)if(auto* station=directPlayerControl(*parent)){
        auto* player=static_cast<PlayerConstruction*>(station->player);
        auto* actor=player?player->identity().defaultVehicle():nullptr;
        if(!actor||player->controlState().controlled!=parent)return;
        auto* life=soldierLife(*actor);if(!life||!life->visual)return;
        for(const auto& binding:data.skeletonIK){
            const auto bone=life->visual->find(binding.bone);if(bone<0)continue;
            auto* target=&producer;
            if(binding.childIndex>=0){
                for(target=child(producer);target;target=target->sibling)
                    if(owner(*target)->childId()==int8_t(binding.childIndex))break;
                if(!target)continue;
            }
            const auto grip=mountedSoldierIkTarget(binding.position,placementTransform(V3{},binding.rotation),
                target->worldTransform(),actor->worldTransform());
            life->visual->applyIk(size_t(bone),grip.position,grip.orientation);
        }
        return;
    }
}
void RemoteActorWorld143::updateSoldierVisual(ObjectNode& node,float seconds){
        auto* life=soldierLife(node);if(!life)return;
        if(!life->firstPerson)updateThirdPersonSoldier(node,seconds);
        if(!(life->stateBits&0x10)||!life->parachute)return;
        // The canopy can open after first-person view was selected. The
        // soldier's frame callback refreshes visibility at 0xd49ec.
        if(life->firstPerson)updateSoldierVisibleSets(node);
        auto& canopy=*life->parachute;
        if((canopy.flags&0x2003)==0x2002){
            auto* part=owner(canopy);
            if(part->definition()->animated)part->animatedVisualUpdate(seconds);
        }
}
void RemoteActorWorld143::updateThirdPersonSoldier(ObjectNode& node,float seconds){
    auto* object=owner(node);auto& soldier=*object->soldier();const auto& data=*object->definition()->soldierSkeleton;
    updateSoldierVisibleSets(node);
    if(soldier.firstPerson||!soldier.visual||!soldier.stateMachines[0]||!soldier.stateMachines[1])return;
    auto& pose=*soldier.visual;auto& lower=*soldier.stateMachines[0];auto& upper=*soldier.stateMachines[1];
    auto* selected=soldier.field3c8<soldier.inventory.size()?soldier.inventory[soldier.field3c8]:nullptr;
    const std::string item=selected?owner(*selected)->definition()->name:std::string{};
    const auto commands=advanceSoldierBodyClocks(*data.animations,lower,upper,seconds,false,false,
        soldier.animationRandom,item,soldier.weaponAnimationUpperState);
    if(commands.face>=0&&!soldier.boundParts.empty()){
        auto* face=owner(*soldier.boundParts.front().first);
        if(face->definition()->animated)face->selectAnimatedState(data.animations,commands.face);
    }
    const bool coarse=soldier.lodDistance>100.f;
    const int depth=coarse?0x10004:-1;
    for(const auto* state:{&lower,&upper})if(state->canSample(0)){
        if(const auto* previous=state->previousAnimationClip())object->animationClip(previous->path).apply(
            pose,state->previousPhase,1.f-state->blend,previous->loop,depth);
        if(const auto* active=state->activeClip())object->animationClip(active->path).apply(
            pose,state->phase,state->blend,active->loop,depth);
    }
    if(!coarse){
        soldier.movementTwist=soldierMovementTwistStep(soldier.movementTwist,soldierMovementTwistTarget(soldier.stateBits),seconds);
        const int spine=pose.find("Bip01 Spine");
        if(spine>=0&&size_t(spine+5)<pose.bones.size()&&data.liePointAngles){
            const auto bounds=*data.liePointAngles;
            applySoldierBodyAim(pose,spine,{soldier.verticalLook,soldier.horizontalLook},lower.flags(),
                {bounds.x,bounds.y},soldier.movementTwist);
        }
    }
    pose.transform(soldierBodySkeletonRoot(data.characterHeight,coarse?0:soldier.movementTwist),depth);
    if(selected&&selected->parent==&node)updateHeldModel(*selected,pose,seconds);
    auto bind=[&](ObjectNode& part,int bone,int count){
        if(part.flags&1||bone<0)return;
        if(count>0)owner(part)->bindSoldierBones(pose,size_t(bone),unsigned(count),seconds);
        else originalSetObjectRelativeTransformation(part,soldierRigidPartRoot(pose.world.at(size_t(bone))));
    };
    for(const auto& [part,binding]:soldier.boundParts)bind(*part,binding.bone,binding.depth);
    for(const auto& worn:soldier.wornParts)bind(*worn.object,worn.bone,worn.copyLinks.value_or(0));
    for(auto* part=child(node);part;part=part->sibling){
        if(part->flags&1)continue;
        auto* mesh=owner(*part)->geometryInstance();
        if(mesh&&mesh->skinnedMesh)if(auto bound=mesh->boundSkeleton.lock())mesh->skinnedMesh->update(*bound);
    }
}
RemoteInfantryView RemoteActorWorld143::updateInfantryView(ObjectNode& node,const simd::float4x4& cameraRelative,float seconds){
    auto* composite=owner(node);auto* life=composite?composite->soldier():nullptr;
    if(!life||!life->firstPerson)return {};
    const auto& data=*composite->definition()->soldierSkeleton;
    RemoteInfantryView view;view.soldier=&node;view.fov=data.firstPersonFov*life->handFovModifier;
    auto* weapon=life->field3c8<life->inventory.size()?life->inventory[life->field3c8]:nullptr;
    const auto* weaponType=weapon?definitionFor(*weapon):nullptr;
    if(weaponType)view.weapon=weapon;
    bool scopeVisible=false;
    if(auto* gun=weapon?owner(*weapon)->firearm():nullptr;gun&&gun->sight&&gun->predicted){
        gun->predicted->zoom().frame(seconds);
        const auto& sight=*gun->sight;
        view.worldFieldOfView=sight.fieldOfView;
        life->handPosition=soldierHandOffsetStep(life->handPosition,sight.handOffsetTarget);
        life->handFovModifier=soldierFovModifierStep(life->handFovModifier,sight.soldierFieldOfViewModifier);
        view.fov=data.firstPersonFov*life->handFovModifier;
        scopeVisible=sight.scopeVisible;
    }
    if(!life->visual||!data.animations||!life->stateMachines[0]||!life->stateMachines[1])return view;
    auto& lower=*life->stateMachines[0];auto& upper=*life->stateMachines[1];
    if(lower.flags()&2)return view;
    const std::string item=weaponType?weaponType->name:std::string{};
    // handleVisualUpdate advances first-person lower/upper selectors 58/1.
    // The upper state already comes from possession, kit pickup and gun selection.
    const auto commands=advanceSoldierBodyClocks(*data.animations,lower,upper,seconds,true,true,
        life->animationRandom,item,life->weaponAnimationUpperState);
    if(commands.weapon>=0&&weaponType&&weaponType->animated)
        owner(*weapon)->selectAnimatedState(data.animations,commands.weapon);
    if(upper.canSample(1)){
        auto& pose=*life->visual;
        if(auto previous=upper.previousAnimationClip()){
            composite->animationClip(previous->path).apply(pose,upper.previousPhase,1.f-upper.blend,previous->loop);
            life->sampledFirstPerson=true;
        }
        if(auto active=upper.activeClip()){
            composite->animationClip(active->path).apply(pose,upper.phase,upper.blend,active->loop);
            life->sampledFirstPerson=true;
        }
    }
    if(!life->sampledFirstPerson)return view;
    auto& pose=*life->visual;
    pose.transform(soldierFirstPersonRoot(cameraRelative,life->cameraShakeTransform,data.center1pHands,life->handPosition));
    for(auto* part=child(node);part;part=part->sibling){
        auto* mesh=owner(*part)->geometryInstance();
        if(!(part->flags&1)&&mesh&&mesh->skinnedMesh&&mesh->boundSkeleton.lock()==life->visual)mesh->skinnedMesh->update(pose);
    }
    if(weapon)updateHeldModel(*weapon,pose,seconds);
    view.sampled=!scopeVisible;return view;
}
void RemoteActorWorld143::setStationOccupiedLod(ObjectNode& station,bool occupied){
    // PlayerControlObject::enter/exit/exitPlayer search for the matching
    // selector itself. Camera::setViewMode performs a separate lookup.
    if(auto* lod=findCollisionLod(&station,traversal_))lod->comparisonValue=occupied?1.f:0.f;
}
void RemoteActorWorld143::setStationSonar(ObjectNode& station,bool active){
    if(auto* sonar=vehicleSeatSonar(station,traversal_)){
        if(active)if(auto* part=owner(*sonar);part&&part->sonar())
            part->sonar()->registeredUpdate=[this,sonar](float seconds){updateSonar(*sonar,seconds);};
        sonar->updateFlags(active?0x1000:0,active?0:0x1000);
    }
}
void RemoteActorWorld143::mountStationObject(ObjectNode& station,ObjectNode& previous){
    auto* holder=owner(previous);
    auto* seat=firstStationChild(station,traversal_,0xc4c6);
    auto& target=seat?*seat:station;
    responses_->removeObject(previous);
    target.appendChild(previous);
    if(holder&&holder->soldier()){
        const auto* seatTemplate=seat?definitionFor(*seat)->seat.get():nullptr;
        auto& life=*holder->soldier();
        life.cameraShakeTransform=matrix_identity_float4x4;
        const uint32_t flags=seatTemplate&&(seatTemplate->flags&0x17)?seatTemplate->flags:0;
        const auto& data=*holder->definition()->soldierSkeleton;
        if(life.visual)life.visual->resetDisabledBoneTree();
        auto setState=[&](unsigned index,const std::string& state){
            if(!data.animations||!life.stateMachines[index])return;
            const int id=data.animations->find(state);
            if(id>=0)life.stateMachines[index]->setCurrent(id);
        };
        setState(1,seatTemplate&&!seatTemplate->upperAnimation.empty()?seatTemplate->upperAnimation:"Ub_SitInVehicle");
        if(life.visual&&(flags&1))life.visual->disableBoneTree("Bip01 Pelvis");
        setState(0,seatTemplate&&!seatTemplate->lowerAnimation.empty()?seatTemplate->lowerAnimation:
            ((flags&0x10)?"Lb_StandInVehicle":"Lb_SitInVehicle"));
        if(life.field3c8<life.inventory.size())if(auto* item=life.inventory[life.field3c8])enableHandItem(*item,false);
        auto* selected=directPlayerControl(station)->selectedCamera();
        if(selected)if(auto* camera=owner(*selected)->camera())soldierView(previous,camera->viewMode==3);
    }
    if(!seat)previous.updateFlags(1,0);
    if(holder&&holder->dynamicResponse())holder->dynamicResponse()->addToCollisionGroup(3);
}
void RemoteActorWorld143::dismountStationObject(ObjectNode& station,ObjectNode& previous){
    auto& control=*directPlayerControl(station);
    const auto& spec=*definitionFor(station)->pco;
    const auto offset=spec.hasRestrictedExit&&control.field1b8?control.alternateExitPosition:spec.exitPosition;
    control.field1b8=false;
    const auto exitPose=originalMatrixMultiply(placementTransform(offset,spec.exitRotation),station.worldTransform());
    demand(previous.parent && &previous.root()==&station.root(),"Vehicle exit has no matching attached object");
    previous.parent->removeChild(previous);
    responses_->addObject(previous);
    previous.updateFlags(0,1);
    previous.setRootAbsoluteTransformation(exitPose);
    if(auto* holder=owner(previous);holder&&holder->dynamicResponse())holder->dynamicResponse()->removeFromCollisionGroup(3);
}
void RemoteActorWorld143::soldierEntry(ObjectNode& node,PlayerConstruction& player){
    auto* composite=owner(node);auto& soldier=*composite->soldier();
    soldierView(node,true);
    if(soldier.visual&&!node.parent)soldier.visual->resetDisabledBoneTree();
    if(soldier.field3c8<soldier.inventory.size())if(auto* item=soldier.inventory[soldier.field3c8])enableHandItem(*item,true);
    if(soldier.visual){soldier.visual->removePostAbsoluteTransforms();soldier.visual->transform();soldier.visual->clearAllIk();}
    auto& d=*composite->definition()->soldierSkeleton;
    for(unsigned i=0;i<2;++i)if(auto& state=soldier.stateMachines[i])state->reset(d.initialStates[i]);
    soldier.verticalLook=soldier.horizontalLook=0;soldier.hasPlayerInput=true;soldier.occupantTeam=player.team();
}
}
