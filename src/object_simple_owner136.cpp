// SPDX-License-Identifier: GPL-3.0-or-later
#include "object_simple_owner136.hpp"
#include "objective161.hpp"
#include "object_landing_gear153.hpp"
#include "object_spawn_point153.hpp"
#include "remote_world_managers133.hpp"
#include "object_soldier151.hpp"
#include "object_kit151.hpp"
#include "object_firearm_life151.hpp"
#include "skeletal_animation.hpp"
#include "vehicle_tracks.hpp"
#include "object_animated_template150.hpp"
#include "animated_bundle_model.hpp"
#include "handheld_model.hpp"
#include "gameplay_audio.hpp"
#include "soldier_action.hpp"
#include "soldier_stance.hpp"
#include "soldier_swim.hpp"
#include "object_spawner.hpp"
#include "supply_depot.hpp"
#include "conquest.hpp"
#include "vehicle_sonar.hpp"
#include "object_floater_template149.hpp"
#include "object_engine149.hpp"
#include "object_spring151.hpp"
#include "object_armor_equipment166.hpp"
#include "object_template_constructors140.hpp"
#include "object_rotational149.hpp"
namespace bf {
struct ObjectSimpleOwner136::Impl {
    std::shared_ptr<const ObjectTemplateDeclaration> definition;
    ObjectSimpleServices136 services;
    ObjectNode object;ObjectIdentityEntry identity;ObjectTemplateFlags flags;
    std::string instanceName;
    std::shared_ptr<StaticObjectResponse> response;
    std::shared_ptr<DynamicObjectResponse140> mobileResponse;
    std::shared_ptr<PointObjectResponse143> pointResponse;
    std::unique_ptr<DynamicPhysicsConstruction140> mobilePhysics;
    std::unique_ptr<PointPhysicsConstruction140> pointPhysics;
    std::optional<AiObjectPhysicsNode> physics;
    std::optional<ObjectConstructionTailState> tail;
    std::unique_ptr<ObjectArmorConstruction141> armor;
    std::optional<ObjectEffectConstruction141> effect;
    std::optional<ObjectEmitterConstruction141> emitter;
    std::optional<ObjectProjectileConstruction143> projectile;
    std::optional<ObjectPcoConstruction143> pco;
    std::optional<ObjectLod> lod;
    bool selectingLod=false;
    ObjectNode* linkedEntryPco=nullptr;
    std::optional<ClientSupplyDepot> supplyDepot;
    std::optional<VehicleSonarState> sonar;
    std::shared_ptr<SkeletalPose> skeleton;
    V2 animatedTextureOffset={0,0};
    std::shared_ptr<const AnimationStates> animationGraph;
    std::optional<AnimationInstance> animation;
    std::vector<std::pair<ObjectNode*,int>> animationBindings;
    std::unique_ptr<ObjectSoldierLife151> soldier;
    std::optional<SoldierSoundState> soldierSound;
    std::optional<ObjectKitItem151> kit;
    std::optional<ObjectKitItem151> flagItem;
    std::optional<RemoteFlagState> flag;
    std::optional<int> kitPartTeam;
    std::optional<ActiveKitState> activeWornPart;
    std::optional<ObjectFirearmLife151> firearm;
    std::optional<ObjectStationCamera150> camera;
    std::optional<ObjectRotationalConstruction149> rotational;
    std::unique_ptr<AircraftRotation> clientRotation;
    std::optional<PassiveVehicleFloater> floater;
    std::optional<ObjectSpring151> spring;
    std::optional<PassiveVehicleWing> wing;
    std::optional<ObjectEngineState> engine;
    std::optional<ObjectLandingGear153> landingGear;
    std::optional<ObjectSpawnPoint153> spawnPoint;
    struct ClientSpawner {
        std::vector<uint32_t> objectIds;
        std::vector<float> lifetimes;
        int32_t group=-1,team=0;
        std::optional<int32_t> startingTeam;
        std::optional<float> delay;
        std::shared_ptr<const ObjectTemplateDeclaration> effect;
        std::optional<uint8_t> index;
    };
    std::optional<ClientSpawner> spawner;
    std::optional<ObjectiveState161> objective;
    std::optional<RemoteControlPointState> controlPoint;
    std::optional<RemoteFlagBaseState> flagBase;
    bool derivedPcoBundle=false;
    std::optional<int8_t> childId;
    std::optional<uint8_t> networkByte;
    std::shared_ptr<StandardMeshInstance> geometry;
    bool allocated=false,constructed=false,initialized=false,released=false,bound=false;
    Impl(std::shared_ptr<const ObjectTemplateDeclaration> value,ObjectSimpleServices136 s,bool derived)
        :definition(std::move(value)),services(std::move(s)),derivedPcoBundle(derived){}
    void selectFlagGeometry(){
        auto* child=object.child(*services.traversal);
        if(!child)return;
        auto* childOwner=services.simpleOwner(*child);
        if(!childOwner||!childOwner->definition()->animated)return;
        auto& flag=*childOwner->impl_;
        const auto& mappings=definition->controlPoint->teamGeometry;
        const auto entry=mappings.find(controlPoint->team);
        if(entry==mappings.end()||entry->second.empty()){child->updateFlags(1);return;}
        child->updateFlags(0,1);
        demand(bool(services.createGeometry),"ControlPoint team selection requires the level geometry manager");
        if(auto mesh=services.createGeometry(entry->second))
            originalSetSimpleObjectGeometry(*child,flag.geometry,std::move(mesh));
        if(child->geometry&&child->geometry->setSkeleton)child->geometry->setSkeleton(flag.skeleton);
    }
    void advanceRotation(V3 input,float seconds,std::optional<V3> velocity,bool recenter){
        if(!clientRotation||!object.parent)return;
        auto& rotation=*clientRotation;auto& state=*rotational;
        for(unsigned i=0;i<3;++i){
            auto& axis=rotation.axes[i];axis.angle=state.angles[i];axis.speed=state.speeds[i];axis.excessInput=state.excess[i];
            if(recenter){axis.angle*=.75f;axis.speed=0.f;}
        }
        if(recenter&&simd_any(rotation.angles()!=state.angles)){
            rotation.publish();originalSetObjectRelativeTransformation(object,rotation.transformation());
        }
        state.inputs=recenter?V3{0,0,0}:input;
        const auto pose=rotation.update(state.inputs,seconds,velocity);
        if(rotation.changed)originalSetObjectRelativeTransformation(object,pose);
        state.angles=rotation.angles();state.firstUpdate=false;state.allClipped=rotation.allClipped;
        for(unsigned i=0;i<3;++i){state.speeds[i]=rotation.axes[i].speed;state.excess[i]=rotation.axes[i].excessInput;}
    }
    void updateEntryPoint(){
        demand(constructed&&!released&&definition->entryRadius,"Entry update needs a live EntryPoint");
        if(linkedEntryPco)return;
        demand(bool(services.pco.pco),"Entry update requires the constructed player-control interface query");
        for(auto* ancestor=object.parent;ancestor;ancestor=ancestor->parent){
            if(services.pco.pco(*ancestor)){linkedEntryPco=ancestor;break;}
        }
        object.updateFlags(0,0x1000);
    }
    void updateSoldier(float seconds,uint32_t updateFlags){
        // BFSoldier::handleUpdate (0xd5a2c, 0xd6118) skips the camera on
        // correction replay and takes one pose-height step on an ordinary tick.
        auto* camera=soldier->firstPerson&&!soldier->dead&&!object.parent&&pco&&!pco->cameras.empty()&&soldier->stateMachines[0]
            ?pco->cameras.front():nullptr;
        if(camera&&!(updateFlags&4)){
            const auto stance=soldierPose(soldier->stateMachines[0]->flags());
            auto relative=camera->relativeTransform();
            const auto old=relative.columns[3].xyz;
            const auto next=advanceSoldierPoseCamera(old,definition->soldierSkeleton->cameras.positions[stance]);
            if(!simd_equal(old,next)){
                relative.columns[3].xyz=next;
                originalSetObjectRelativeTransformation(*camera,relative);
            }
        }
        // The collision clock follows the camera block even without a selected camera.
        // A correction update skips both at 0xd5a30 and resumes at 0xd63e0.
        if(!(updateFlags&4)&&soldier->collision&&soldier->visual&&soldier->stateMachines[0]&&soldier->stateMachines[1]){
            const auto& skeleton=*definition->soldierSkeleton;
            SoldierSkeletonCollision::Update input;
            input.seconds=seconds;input.simulationFps=services.simulationFps;input.disabled=object.flags&1;
            input.hasPhysics=physics||mobilePhysics||pointPhysics;input.firstPerson=soldier->firstPerson;
            SoldierSkeletonCollision::updatePose(soldier->collisionPoseTimer,*soldier->collision,skeleton.characterHeight,input,
                *skeleton.animations,*soldier->stateMachines[0],*soldier->stateMachines[1],*soldier->visual,
                soldier->animationRandom,services.animationClip);
        }
        if(camera&&services.projectile.waterLevel){
            const float water=services.projectile.waterLevel();
            const auto swim=updateSoldierSwimming(soldier->stateMachines[0]->flags(),water,water,
                object.worldPosition().y,camera->worldPosition().y);
            if(swim.transition!=SwimTransition::None){
                const bool enter=swim.transition==SwimTransition::Enter;
                for(size_t index=0;index<soldier->stateMachines.size();++index){
                    const char* state=index==0?(enter?"Lb_StartSwim":"Lb_EndSwim"):(enter?"Ub_StartSwim":"Ub_EndSwim");
                    const int target=definition->soldierSkeleton->animations->find(state);
                    if(target>=0&&soldier->stateMachines[index])soldier->stateMachines[index]->setCurrent(target);
                }
            }
            if(swim.bodyY&&mobilePhysics&&mobilePhysics->separateUpdate){
                auto position=object.worldPosition();
                position.y=*swim.bodyY;
                object.setPhysicsPosition(position);
            }
        }
        if(!(updateFlags&4))updateSoldierSound(seconds);
    }
    void updateSoldierSound(float seconds){
        if(!soldierSound||!tail->sound)return;
        const auto& sound=*tail->sound;
        const auto trigger=soldierSoundTrigger(object.parent!=nullptr,
            [this]{const auto& upper=soldier->stateMachines[1];return upper?upper->sound():0;},
            [this]{const auto& lower=soldier->stateMachines[0];return lower?lower->sound():0;});
        auto selection=soldierSound->update(seconds,trigger,soldier->animationRandom);
        if(!selection)return;
        if(selection->stopFalling)sound.playPerformance(16,true);
        const auto slot=selection->trigger-1;
        if(selection->patches.empty())sound.playPerformance(slot,false);
        else for(auto patch:selection->patches)sound.playPatch(slot,patch);
    }
    ObjectNode* animatedGrandchild(){
        auto* first=object.child(*services.traversal);return first?first->child(*services.traversal):nullptr;
    }
    void selectAnimatedState(std::shared_ptr<const AnimationStates> graph,int index){
        if(definition->animated->useSkeletonPartAsMain){
            auto* next=animatedGrandchild();
            if(next&&next->templateClass==0x949c){
                demand(bool(services.simpleOwner),"AnimatedBundle state forwarding requires the child's actual owner");
                auto* target=services.simpleOwner(*next);demand(target,"AnimatedBundle state recipient has no constructor");
                target->selectAnimatedState(std::move(graph),index);
            }
            return;
        }
        if(!animation){
            animationGraph=std::move(graph);animation.emplace(*animationGraph);object.updateFlags(0x2000,0);
        }
        if(animation->setCurrent(index))animatedVisualUpdate(0);
    }
    void animatedVisualUpdate(float seconds){
        const auto& source=*definition->animated;
        if(animation){
            animation->checkTransitions(services.soldierAnimationRandom);
            const bool reset=animation->current!=animation->previousState&&animationGraph->states.at(animation->current).resetSkeleton;
            animation->update(seconds,0,services.soldierAnimationRandom,definition->name);
            if(reset){
                demand(skeleton&&source.skeleton,"AnimatedBundle reset state needs the authored skeleton");
                for(size_t n=0;n<skeleton->bones.size();++n)skeleton->bones[n].local=source.skeleton->bones[n].local;
            }
        }
        if(auto* next=animatedGrandchild()){
            if(next->flags&0x2000)next->updateFlags(0,0x2000);
            if(next->templateClass==0x949c||next->templateClass==0x9494||next->templateClass==0x9497){
                demand(bool(services.simpleOwner),"AnimatedBundle visual update requires the child's actual owner");
                auto* target=services.simpleOwner(*next);demand(target,"AnimatedBundle visual child has no constructor");
                target->animatedVisualUpdate(seconds);
            }
        }
        const bool sampledPose=skeleton&&animation&&animation->canSample(0)&&animation->activeClip();
        if(skeleton&&animation&&animation->canSample(0)){
            demand(bool(services.animationClip),"AnimatedBundle sampling requires the level animation resources");
            if(auto previous=animation->previousAnimationClip())services.animationClip(previous->path).apply(
                *skeleton,animation->previousPhase,1-animation->blend,previous->loop);
            if(auto current=animation->activeClip())services.animationClip(current->path).apply(
                *skeleton,animation->phase,animation->blend,current->loop);
        }
        if((source.textureSpeed.x!=0||source.textureSpeed.y!=0)&&object.parent&&services.simpleOwner){
            const auto* parent=services.simpleOwner(*object.parent);
            if(parent&&parent->engine()){
                const auto& drive=parent->engine()->state();
                advanceAnimatedTextureOffset(animatedTextureOffset,source.textureSpeed,
                    drive.differentialRPM(object.relativeTransform().columns[3].x),drive.currentRatio());
                if(geometry)geometry->animatedTextureOffset=animatedTextureOffset;
            }
        }
        if(!skeleton)return;
        const bool childPose=!skeleton->bones.empty()&&source.childBones.size()==skeleton->bones.size();
        if(childPose){
            size_t bone=0;
            int ordinal=0;
            for(auto* child=object.child(*services.traversal);child&&bone<source.childBones.size();child=child->sibling,++ordinal){
                if(source.childBones[bone].child!=ordinal)continue;
                auto& local=skeleton->bones[bone++].local;
                local=matrix_identity_float4x4;
                local.columns[3].xyz=child->relativeTransform().columns[3].xyz;
            }
            if(bone<source.childBones.size()&&services.objectDiagnostic)
                services.objectDiagnostic("AnimatedBundle resolved "+std::to_string(bone)+" of "+
                    std::to_string(source.childBones.size())+" live child bones in "+definition->name);
        }
        if(source.useSkeletonPartAsMain){
            demand(skeleton->bones.size()>=2,"AnimatedBundle main-part pose requires bones zero and one");
            originalSetObjectRelativeTransformation(object,animatedBundleMainRoot(skeleton->bones[0].local,skeleton->bones[1].local));
        }else skeleton->transform();
        if((childPose||sampledPose)&&geometry&&geometry->skinnedMesh&&geometry->boundSkeleton.lock()==skeleton){
            geometry->skinnedMesh->update(*skeleton);
            geometry->hasChildBonePose=childPose;
            geometry->hasSampledAnimationPose=sampledPose;
        }
        for(const auto& [bound,bone]:animationBindings)if((bound->flags&3)==2)
            originalSetObjectRelativeTransformation(*bound,animatedBundleBoundChild(skeleton->bones.at(size_t(bone)).local));
    }
#include "object_armor_dispatch166.inc"
    void construct(const std::function<void(ObjectNode&)>& onAllocated){
        demand(!allocated,"SimpleObject cannot repeat a partial constructor");
        demand(definition&&(definition->objective||definition->controlPoint||definition->flagBase||definition->flag||definition->area||definition->obstacleDamage||definition->lensFlare||definition->spawnPoint||definition->sonar||definition->supplyDepot||definition->landingGear||definition->soldierSkeleton||definition->firearms||definition->kit||definition->kitPart||definition->templateClass==0x947d||definition->templateClass==0x947e||definition->templateClass==0x9477||definition->templateClass==0xc4c6||definition->templateClass==0x94a7||definition->templateClass==0x9471||definition->templateClass==0x9474||definition->templateClass==0x949c||definition->templateClass==0x9472||definition->templateClass==0x9475||definition->templateClass==0x9495||definition->templateClass==0x9476||definition->templateClass==0x9478||definition->templateClass==0x9483||definition->spring||(services.clientSpawnerTemplate&&definition->templateClass==0x94a1)||(derivedPcoBundle&&definition->templateClass==0xc4c2)),"SimpleObject owner requires its recovered concrete class constructor");
        const auto& d=*definition;
        if(!d.unappliedCommands.empty()){
            const auto& first=d.unappliedCommands.front();
            throw std::runtime_error(d.type+" "+d.name+" requires "+first.name+" at "+
                first.source.file+":"+std::to_string(first.source.line));
        }
        demand((d.simplePhysicsKnownMask&0x7f)==0x7f&&(d.simplePhysicsFlags&0x10),
            "SimpleObject requires its recovered PhysicsNode/Response constructors");
        demand(!(d.simplePhysicsFlags&0x40),
            "SimpleObject requires its concrete decal factory");
        // NetworkableInfo is consumed by init, after concrete construction and
        // child resource requests. originalInitializeSimpleObject retains the
        // actual factory guard at that reached call, not before allocation.
        // Explicit component admission before allocating native storage. These
        // checks are not original failure branches or substituted game state.
        demand(!services.game->getIsAiLevel(),"SimpleObject AI/portal construction requires actual AI owners");
        allocated=true;object.templateClass=d.templateClass;
        if(onAllocated)onAllocated(object);
        object.flags=0x02090400;object.cachedBoundingRadius=.01f;
        flags=originalObjectTemplateFlagBinding(definition);object.objectTemplate=&flags;
        identity.object=&object;services.identities->constructIdentity(identity);
        ObjectWorldObjectBindings worldBinding{[this]{return object.boundingRadius(*services.traversal);},[this]{return instanceName;},0};
        if(d.templateClass==0x9477)worldBinding.update=[this](float,uint32_t){updateEntryPoint();};
        else if(d.templateClass==0x947d)worldBinding.update=[this](float seconds,uint32_t){
            if(!rotational||!clientRotation)return;
            std::optional<V3> velocity;
            if(definition->rotational->lesserYawAtSpeed>0&&services.simpleOwner){
                if(auto* root=services.simpleOwner(object.root())){
                    if(auto* body=root->dynamicPhysics())velocity=body->linear.velocity;
                    else if(auto* body=root->pointPhysics())velocity=body->linear.velocity;
                }
            }
            advanceRotation(rotational->inputs,seconds,velocity,false);
        };
        else if(d.soldierSkeleton)worldBinding.update=[this](float seconds,uint32_t flags){updateSoldier(seconds,flags);};
        else if(d.sonar)worldBinding.update=[this](float seconds,uint32_t flags){
            if(!(flags&4)&&sonar&&sonar->registeredUpdate)sonar->registeredUpdate(seconds);
        };
        else if(d.firearms)worldBinding.update=[this](float seconds,uint32_t flags){
            // FireArms::handleUpdate's ordinary branch; correction replay must
            // not advance local firing, sound, heat or model recoil twice.
            if(!(flags&4)&&!(object.flags&1)&&firearm&&firearm->updateMountedPrediction)
                firearm->updateMountedPrediction(seconds);
        };
        if(d.hasArmor&&!d.armor.effectDeclarations.empty()&&services.armorParticles.start){
            worldBinding.update=[this,inherited=std::move(worldBinding.update)](float seconds,uint32_t flags){
                // SimpleObject's ordinary update calls Armor before the derived behavior.
                if(armor&&!(flags&4)&&!(object.flags&1)){
                    auto& node=object.root();
                    auto* root=ownerOf(node);
                    ArmorParticleMotion motion;motion.center=node.worldPosition();
                    if(root&&root->mobilePhysics){
                        motion.velocity=root->mobilePhysics->linear.velocity;
                        motion.angularVelocity=root->mobilePhysics->rotationalSpeed;
                    }else if(root&&root->pointPhysics)motion.velocity=root->pointPhysics->linear.velocity;
                    armor->updateParticles(services.armorParticles,motion);
                }
                if(inherited)inherited(seconds,flags);
            };
        }
        services.world->bind(identity,std::move(worldBinding));bound=true;
        tail.emplace(d.destroyed);
        const DynamicPhysicsServices140 nodeServices{services.physics,(d.simplePhysicsFlags&8)?services.pointFramesBeforeSleep:services.framesBeforeSleep,
            [this]{return definition->simplePhysics.drag;},[this]{return definition->simplePhysics.mass;},
            [this]{return definition->simplePhysics.dragOffset;},[this]{return definition->simplePhysics.centerOfMassOffset;},[this]{return definition->simplePhysics.inertiaModifier;}};
        const bool vehiclePart=d.templateClass==0x9476||d.templateClass==0x9478||d.templateClass==0x9483;
        if(vehiclePart||d.spring){
            demand(services.physics&&services.framesBeforeSleep&&(d.spring||d.rotational),
                "Vehicle physics component requires the level physics manager and its rotational template");
            // These specialized constructors call PhysicsNode C2, bind the
            // owner and register even when hasMobilePhysics is clear. They
            // bypass the ordinary SimpleObjectTemplate drag/mass setters.
            auto node=std::make_unique<DynamicPhysicsConstruction140>(services.framesBeforeSleep());
            if(d.engine){
                // PhysicsEngine::init constructs a temporary base PhysicsNode
                // before querying IEngineTemplate. It never registers the temporary.
                DynamicPhysicsConstruction140 temporary(services.framesBeforeSleep());
                engine=originalConstructEngine149(d);
            }
            node->owner=&object;
            if(d.spring)spring.emplace(*d.spring);
            if(d.templateClass==0x9478){
                demand(bool(d.floater),"FloatingBundle requires its authored physical properties");
                auto& instance=floater.emplace();
                instance.minLift=d.floater->minimumLift;instance.maxLift=d.floater->maximumLift;
                instance.hullHeight=d.floater->hullHeight;instance.sinkingSpeedModifier=d.floater->sinkingSpeedModifier;
                const auto& r=*d.rotational;
                instance.pitch={r.minimum.y,r.maximum.y,r.maximumSpeed.y,r.acceleration.y,r.constantSpeed.y,0,0,r.rememberExcess,0};
                instance.pitchBinding=std::to_string(r.input[1]);instance.automaticReset=r.automaticReset;
            }
            ++node->references;
            mobilePhysics=std::move(node);
            services.physics->add(mobilePhysics->registration);
        }else if(d.simplePhysicsFlags&1){
            if(d.simplePhysicsFlags&8)originalConstructPointPhysics143(object,pointPhysics,nodeServices);
            else originalConstructDynamicPhysics140(object,mobilePhysics,nodeServices);
        }
        else physics.emplace(originalAiStaticPhysicsNode());
        if(d.simplePhysicsFlags&2)object.updateFlags(0x200);
        const ObjectResponseConstructionInputs responseInputs{uint8_t(d.simplePhysicsFlags),uint8_t(d.simplePhysicsKnownMask),
            [this]{return definition->permanentGrip;},[this]{return definition->collisionGroups;}};
        const auto responseAdd=[this](ObjectNode& value){services.responses->addObject(value);};
        if(d.simplePhysicsFlags&8)originalConstructPointResponse143(object,pointResponse,responseInputs,responseAdd);
        else if(d.simplePhysicsFlags&1)originalConstructDynamicResponse140(object,mobileResponse,responseInputs,responseAdd);
        else originalConstructStaticObjectResponse(object,response,responseInputs,responseAdd);
        if(d.simplePhysicsFlags&0x20)object.updateFlags(0x80);
        originalConstructObjectDecal(object,*tail,{[this]{return uint8_t(definition->simplePhysicsFlags);},uint8_t(d.simplePhysicsKnownMask),{}});
        if(!d.geometryName.empty()){
            demand(bool(services.createGeometry),"SimpleObject geometry branch needs its actual geometry manager");
            if(auto created=services.createGeometry(d.geometryName))originalSetSimpleObjectGeometry(object,geometry,std::move(created));
        }
        originalConstructObjectUpdateArmor(object,{[this]{return definition->destroyed;},[this]{return definition->hasArmor;},
            [this](ObjectNode& owner){
                armor=originalConstructArmor141(owner,definition->armor,{services.armorPlayerPresent,[this](unsigned message){
                    // SimpleObject::handleMessage during its C2: no parent,
                    // AI/weapon, attached Armor or SoundObject exists yet.
                    demand(message==21&&!armor&&!object.parent&&tail&&!tail->sound,
                        "Unexpected initial SimpleObject Armor message state");
                },services.effects.findTemplate});
                armor->state.message=[this](unsigned message){receiveArmorMessage(message);};
                armor->state.selectDestroyedLod=[this](bool destroyed){
                    originalSelectArmorDestroyedLod(object,*services.traversal,destroyed);
                };
                armor->state.explosion=[this]{
                    if(services.clientArmorExplosion)services.clientArmorExplosion(object,armor->state);
                };
            }});
        demand(!services.game->admitsAiComponent(services.aiMainPresent,[this]{return !definition->aiTemplateName.empty();}),
            "SimpleObject reached an unresolved AI component constructor");
        auto sound=services.sound;sound.templateClass=[this]{return definition->templateClass;};
        if(d.soldierSkeleton&&services.configureSoldierSoundLanguage)
            sound.configureSoldierLanguage=[this]{services.configureSoldierSoundLanguage(definition->name);};
        originalInitializeObjectSound(object,*tail,*d.sound,sound);
        originalConstructObjectPortalPassing(object,{[this]{return services.game->getIsAiLevel();},
            [this]{return definition->portalPassing.enabled;},[this]{return definition->portalPassing.coordinate;},nullptr});
        if(d.templateClass==0x94a7){
            object.lod=&lod.emplace();
            lod->children.reserve(2);
            originalInitializeBundleChildren(object,d.children.size(),services.bundleChildren);
            if(!d.lodSelectorName.empty()){
                demand(bool(services.findLodSelector),"LOD factory requires its selector template manager");
                const auto selector=services.findLodSelector(d.lodSelectorName);
                if(selector){
                    if(!selector->unappliedCommands.empty()){
                        const auto& command=selector->unappliedCommands.front();
                        throw std::runtime_error("LOD selector "+selector->name+" requires "+command.name+" at "+
                            command.source.file+":"+std::to_string(command.source.line));
                    }
                    auto path=originalLodPath(selector->path);
                    lod->selectorClass=originalLodSelectorClass(canonical(selector->type));
                    demand(lod->selectorClass!=0,
                           "LOD factory requires the declared selector class");
                    if(lod->selectorClass==distanceCompare2LodSelectorClass)services.traversal->comparisonLodValue=0;
                    auto thresholds=lod->selectorClass==distanceCompareLodSelectorClass?selector->comparisons:originalDistanceLodThresholds(*selector);
                    lod->relativeLevel=[this,thresholds=std::move(thresholds),path=std::move(path),hasDestroyed=selector->hasDestroyedLod,distance=selector->comparisonDistance](const ObjectNode&){
                        // CompareLodSelector stores the comparison on the instance and never traverses its path during selection.
                        if(lod->selectorClass==compareLodSelectorClass)
                            return originalCompareLodLevel(thresholds,lod->comparisonValue);
                        demand(!selectingLod,"Native guard: cyclic LOD selector path");
                        selectingLod=true;
                        struct SelectionScope {bool& active;~SelectionScope(){active=false;}} scope{selectingLod};
                        auto& target=originalLodPathTarget(object,path,*services.traversal,services.objectDefinition);
                        ObjectDistanceLodServices view{services.effects.cameraPosition,
                            [this]{return services.traversal->distanceLodFactor;},services.lodRenderView,services.traversal->renderFrame};
                        if(lod->selectorClass==distanceCompare2LodSelectorClass)
                            return originalDistCompare2LodLevel(target,thresholds,view,*services.traversal,hasDestroyed,lod->useDestroyedLod);
                        if(lod->selectorClass==distanceCompareLodSelectorClass){
                            const bool exterior=view.frame&&(&*lod==view.frame->cameraExterior||&*lod==view.frame->stationExterior);
                            return originalDistCompareLodLevel(target,thresholds,distance,exterior?0.f:lod->comparisonValue,view);
                        }
                        return originalDistanceLodLevel(target,thresholds,view,*services.traversal);
                    };
                }
            }
        }else if(d.controlPoint||d.area||d.obstacleDamage||d.sonar||d.landingGear||d.firearms||d.kit||d.flag||d.kitPart||d.soldierSkeleton||d.templateClass==0x947d||d.templateClass==0xc4c6||d.templateClass==0x9471||d.templateClass==0x9474||d.templateClass==0x949c||d.templateClass==0x9472||d.templateClass==0x9495||derivedPcoBundle||vehiclePart||d.spring)originalInitializeBundleChildren(object,d.children.size(),services.bundleChildren);
        else demand(d.children.empty(),"SimpleObject cannot carry Bundle child declarations");
        if(vehiclePart){
            rotational=originalConstructRotational149(object);
            if(d.wing)wing=originalConstructWing149(d);
            if(engine&&(d.engine->type&16)){
                // Message 4 runs through RotationalBundle before setting the
                // engine running byte. enterPush is a single return instruction.
                demand(!object.firstChild,"Self-starting Engine requires message 4 dispatch to its concrete child objects");
                engine->state().running=true;
            }
        }
        if(spring)object.updateFlags(0x1000);
        if(d.templateClass==0x947d||d.landingGear)rotational=originalConstructRotational149(object);
        if(d.landingGear)landingGear=originalConstructLandingGear153(rotational->angles,tail->sound.get());
        if(d.templateClass==0x9472){
            demand(d.stationCamera&&d.rotational&&!object.parent,"Camera constructor requires its unparented RotationalBundle");
            rotational=originalConstructRotational149(object);
            camera=ObjectStationCamera150{d.stationCamera.get(),d.stationCamera->pcoId};
        }
        if(d.templateClass==0x949c||d.controlPoint||d.firearms){
            demand(bool(d.animated),"AnimatedBundle requires its derived template");
            if(d.animated->skeleton){skeleton=std::make_shared<SkeletalPose>(*d.animated->skeleton);object.updateFlags(0x2000,0);}
            // Original walks siblings at each depth, then descends through the
            // first object's child. This differs from a recursive preorder.
            unsigned depth=0;
            for(auto* level=&object;level;level=level->child(*services.traversal),++depth){
                int ordinal=0;
                for(auto* member=level;member;member=member->sibling,++ordinal){
                    if(member->geometry&&member->geometry->setSkeleton)member->geometry->setSkeleton(skeleton);
                    if(depth==1)for(const auto& binding:d.animated->bindings)if(binding.child==ordinal){
                        animationBindings.emplace_back(member,binding.bone);break;
                    }
                }
            }
            if(animationBindings.size()!=d.animated->bindings.size()&&services.objectDiagnostic)
                services.objectDiagnostic("animatedBundle() bindToSkeleton, all parts not found. sz="+
                    std::to_string(animationBindings.size())+" != "+std::to_string(d.animated->bindings.size()));
            if(tail->sound){demand(bool(tail->sound->play),"AnimatedBundle requires its attached sound");tail->sound->play();}
            if(!d.animated->skeletonIK.empty())object.updateFlags(0x2000,0);
            if(!d.animated->initialAnimation.empty()&&services.animationStates)if(auto graph=services.animationStates()){
                const int index=graph->find(d.animated->initialAnimation);
                if(index>=0)selectAnimatedState(std::move(graph),index);
            }
        }
        if(d.templateClass==0x9474){demand(d.effect&&services.random,"EffectBundle requires its actual distribution and shared RNG");effect=originalConstructEffect141(object,*d.effect,*services.random);}
        if(d.templateClass==0x9475){demand(bool(d.emitter),"Emitter lacks constructor template state");emitter=originalConstructEmitter141(object);}
        if(d.templateClass==0x9495){
            demand(bool(d.projectile),"Projectile lacks constructor template state");
            projectile=originalConstructProjectileTail143(object,*d.projectile,d.material,services.projectile,[this](float value){
                if(pointPhysics)pointPhysics->gravityModifier=value;
                else if(mobilePhysics)mobilePhysics->gravityModifier=value;
                else demand(bool(physics),"Projectile gravity setter has no actual PhysicsNode"); // Static virtual0x7fb4c8 is empty.
            });
        }
        if(d.sonar){
            sonar=VehicleSonarState{d.sonar.get()};
            object.updateFlags(0,0x1002);
            if(tail->sound){
                demand(bool(tail->sound->stop),"SonarObject requires its attached SoundObject stop operation");
                tail->sound->stop();
            }
        }
        if(d.flag){
            auto& item=flagItem.emplace();
            item.index=d.flag->itemIndex;item.type=d.flag->itemType;item.team=d.flag->itemTeam;
            flag.emplace().returnTime=d.flag->timeToRespawn;
            object.updateFlags(0x1008); // Flag ctor 0xefb28. A joining client has no FlagBase link.
        }
        if(d.flagBase){
            flagBase.emplace();
            object.updateFlags(0x1000);
        }
        if(d.supplyDepot){
            demand(services.effects.hasGameServer&&!services.effects.hasGameServer(),"SupplyDepot requires its client construction context");
            supplyDepot.emplace(*d.supplyDepot,[this](const auto& name)->std::optional<uint32_t>{
                demand(bool(services.effects.findTemplate),"SupplyDepot requires its repair template manager");
                if(auto found=services.effects.findTemplate(name))return found->id();
                return {};
            });
        }
        if(d.spawnPoint){
            demand(services.spawnPoints,"BFSpawnPoint construction requires the level's spawn manager");
            const auto& p=*d.spawnPoint;
            object.dirtySpawnGroup=[this]{
                if(auto* group=services.spawnPoints->group(uint32_t(definition->spawnPoint->group)))group->positionDirty=true;
            };
            spawnPoint=ObjectSpawnPoint153{p.rotation,object.worldPosition()+p.offset,p.offset,p.preventionDelay,-p.preventionDelay,p.id,p.active};
        }
        if(d.kitPart&&d.kitPart->active)activeWornPart.emplace(*d.kitPart->active);
        if(d.firearms)firearm.emplace(*d.firearms).construct(d.templateClass==0x9497,services,tail->sound);
        if(d.kit)originalConstructKit151(object,*d.kit,kit.emplace(),services.itemIndex,services.objectDiagnostic);
        if(d.soldierSkeleton){
            soldier=std::make_unique<ObjectSoldierLife151>();
            soldier->animationRandom=services.soldierAnimationRandom;
            if(tail->sound&&services.soldierSoundProfile&&tail->sound->playPerformance&&tail->sound->playPatch)
                soldierSound.emplace(*services.soldierSoundProfile);
            soldier->construct(object,d,pco.emplace(),services.pco,services.geometryForObject);
            if(const auto& find=services.projectile.findTemplate){
                soldier->explosivePack=find("ExpPack");
                soldier->medPack=find("MedPack");
                soldier->repairPack=find("RepairPack");
            }
            skeleton=soldier->visual;
            // BFSoldier ctor 0xcc63c..0xcc654 stops the SoundObject that
            // SimpleObject just started. Later animation triggers select its performances.
            if(tail->sound){demand(bool(tail->sound->stop),"BFSoldier requires its constructed sound object");tail->sound->stop();}
        }
        if(derivedPcoBundle){demand(d.pco&&services.pco.manager,"PCO requires its typed declaration and actual manager");pco=originalConstructPco143(object,*d.pco);}
        if(d.templateClass==0x9477){
            demand(d.entryRadius.has_value(),"EntryPoint requires its concrete template");
            // +0x114 remains null until the original registered object update,
            // when the vehicle has completed construction and parent attachment.
            object.updateFlags(0x1000);
        }
        if(d.templateClass==0x94a1){
            demand(bool(d.spawner),"ObjectSpawner requires its authored declaration");
            const auto& source=*d.spawner;
            auto& state=spawner.emplace();
            state.team=source.team;state.startingTeam=source.team;
            state.effect=services.clientSpawnerTemplate(source.effectOnSpawn);
            demand(source.maxSpawned<=1000000,"ObjectSpawner capacity exceeds native allocation boundary");
            state.objectIds.assign(source.maxSpawned,UINT32_MAX);
            state.lifetimes.assign(source.maxSpawned,source.timeToLive);
            for(const auto& [team,name]:source.templates){
                (void)team;
                if(auto target=services.clientSpawnerTemplate(name))
                    services.identities->addObjectToPrecache(target.get());
            }
            // No IGameServer: the ctor calls the spawner destroy override.
            // Its slots and last-spawned ID are empty and its group is -1.
            // It removes the spawner registration without destroying IObject.
            services.identities->removeObjectSpawner(identity);
        }
        if(d.objective){
            demand(services.objectiveManager,"Client Objective requires its level manager");
            auto& state=objective.emplace();
            state.team=d.objective->team;
            state.delay=d.objective->delay;
            state.target=d.objective->target;
            state.showTarget=d.templateClass==0x94b6;
            object.updateFlags(0x2000a08,0);
            services.objectiveManager->clientObjectives.push_back(&object);
        }
        if(d.area){
            demand(services.setupAreaObject,"AreaObject requires the level's Setup owner");
            object.updateFlags(0x4000);object.updateFlags(0x1000);object.updateFlags(0x40000);
            object.updateFlags(0x800);object.updateFlags(2);
            *services.setupAreaObject=&object;
        }
        if(d.controlPoint){
            controlPoint.emplace();
            controlPoint->team=d.controlPoint->unableToChangeTeam?d.controlPoint->team:-1;
            object.updateFlags(0,2);
        }
        constructed=true;
    }
    void initialize(){
        demand(constructed&&!released,"SimpleObject initialization requires its live constructor");
        if((landingGear||camera||wing||definition->templateClass==0x947d)&&object.parent){
            const auto& d=*definition->rotational;
            clientRotation=std::make_unique<AircraftRotation>();
            clientRotation->authored=object.relativeTransform();
            clientRotation->pivot=d.pivot;clientRotation->automaticReset=d.automaticReset;
            clientRotation->lesserYawAtSpeed=d.lesserYawAtSpeed;
            for(unsigned i=0;i<3;++i)clientRotation->axes[i]={d.minimum[i],d.maximum[i],d.maximumSpeed[i],
                d.acceleration[i],d.constantSpeed[i],0,0,d.rememberExcess,0};
        }
        ObjectInitializationServices init;
        init.networkableInfo=[this](ObjectNode&){return definition->networkableInfo;};
        init.createNetworkable=services.createNetworkable;
        init.queryPlayerControl=[this](ObjectNode&){return pco.has_value();};
        init.directAiInit=[](ObjectNode&){return std::function<void()>{};};
        init.gamePortalGate=[this]{return services.game->getIsAiLevel();};
        init.queryWeaponInit=[](ObjectNode&){return std::function<void()>{};};
        originalInitializeSimpleObject(object,init);
        if(flag)services.identities->addFlag(identity);
        if(controlPoint){
            controlPoint->index=services.identities->addControlPoint(identity);
            selectFlagGeometry();
        }
        if(definition->area&&tail->sound){
            demand(bool(tail->sound->stop),"AreaObject init requires the bound sound's stop operation");
            tail->sound->stop();
            if(tail->sound->bindArea)tail->sound->bindArea(definition->area);
        }
        if(spawnPoint)services.spawnPoints->addPoint(uint32_t(definition->spawnPoint->group),object);
        if(supplyDepot)services.identities->addSupplyDepot(identity);
        if(effect)originalInitializeEffect141(object,*effect,*definition->effect,services.objectDefinition,services.effects.start);
        if(emitter)originalInitializeEmitter141(object,*definition->emitter,services.effects.start);
        if(projectile){
            demand(definition->networkableInfo.empty()||bool(services.directNetworkablePresent),"Projectile init requires its actual direct network component query");
            if(services.directNetworkablePresent&&services.directNetworkablePresent(object))projectile->ended=true;
        }
        if(firearm)firearm->initialize(object,services);
        if(soldier){
            demand(services.pco.manager,"BFSoldier requires its level control-object manager");
            services.pco.manager->add(identity);
        }else if(pco)originalInitializePco143(object,identity,*pco,services.pco);
        if(spring){
            spring->suspension.rest=object.relativeTransform().columns[3].xyz;
            for(auto* child=object.child(*services.traversal);child;child=child->sibling){
                if(child->templateClass!=0x9474)continue;
                demand(bool(services.effects.stop),"Spring init requires its child EffectBundle");
                services.effects.stop(*child);
            }
        }
        if(spawner)spawner->index=services.identities->addObjectSpawner(identity);
        initialized=true;
    }
    void addPlayingEmitter(){
        demand(bool(effect),"Playing emitter count requires an actual EffectBundle");
        if(effect->lifetime>0||definition->effect->minimumDepth>=0)return;
        if(!effect->playingEmitters)object.updateFlags(0,1);
        ++effect->playingEmitters;
        if(object.parent&&object.parent->templateClass==0x9474){
            demand(bool(services.effects.addPlayingEmitter),"Nested EffectBundle needs its parent owner");services.effects.addPlayingEmitter(*object.parent);
        }
    }
    void removePlayingEmitter(){
        demand(bool(effect),"Emitter count requires its parent EffectBundle");
        if(effect->lifetime>0||definition->effect->minimumDepth>=0)return;
        if(effect->playingEmitters)--effect->playingEmitters;
        if(!effect->playingEmitters)object.updateFlags(1,0);
        if(object.parent&&object.parent->templateClass==0x9474)services.effects.removePlayingEmitter(*object.parent);
    }
    void stopEffect(){
        demand(constructed&&!released,"Effect stop needs its constructed owner");
        if(emitter){
            const auto& d=*definition->emitter;
            if(d.serverOnly&&!services.effects.hasGameServer())return;
            object.updateFlags(1,0x3000);emitter->fields118to128[0]=0;
            if(object.parent&&object.parent->templateClass==0x9474)services.effects.removePlayingEmitter(*object.parent);
            if(d.looping){
                emitter->field114=services.random->sample(d.lifetime);
                emitter->fields118to128[1]=0;
            }else if(!object.parent)destroy();
            return;
        }
        if(effect){
            demand(bool(services.effects.particlesDisabled),"Effect stop requires the particle setting");
            demand(!services.effects.particlesDisabled(),"Suppressed effects require the server-only child dispatch");
            if(definition->effect->minimumDepth>=0)return;
        }
        demand(effect||definition->templateClass==0x9471||definition->templateClass==0x947e,"Unsupported effect stop receiver");
        for(auto* child=object.firstChild;child;child=child->sibling)services.effects.stop(*child);
    }
    void startEffect(){
        demand(constructed&&!released,"Effect start needs its actual constructed owner");
        if(emitter){demand(bool(services.random),"Emitter start needs the original shared RNG");
            originalStartEmitter142(object,*emitter,*definition->emitter,definition->emittedTemplateName,*services.random,services.effects);return;}
        if(effect){
            demand(bool(services.effects.particlesDisabled),"Effect start requires the original particle-debug setting");
            demand(!services.effects.particlesDisabled(),"Suppressed effects require the original server-only child dispatch");
            if(definition->effect->minimumDepth>=0)return;
            if(tail->sound){
                demand(tail->sound->play&&tail->sound->setModifier,"Effect start needs its attached SoundObject");
                tail->sound->play();
                tail->sound->setModifier(0,effect->elapsed);
                tail->sound->setModifier(1,effect->startTime);
            }
        }
        demand(effect||definition->obstacleDamage||definition->templateClass==0x9471||definition->templateClass==0x947e,"Unsupported effect start receiver");
        // Bundle forwards message0 in sibling order, then SimpleObject's
        // base handler takes its no-op arm (only messages19..21 have effects).
        for(auto* child=object.firstChild;child;child=child->sibling){
            demand(bool(services.effects.start),"Effect start needs each actual child owner");services.effects.start(*child);
        }
    }
    void unregisterSpawner(){
        services.identities->removeObjectSpawner(identity);
        if(spawner->group!=-1&&services.spawnPoints)
            services.spawnPoints->removeObjectSpawner(uint32_t(spawner->group),identity.id);
    }
    void destroy(){
        demand(constructed&&!released,"Destroy needs live SimpleObject");
        if(supplyDepot){
            services.destruction->removeMessagesTo(object);
            services.identities->removeSupplyDepot(identity);
        }
        if(spawner){unregisterSpawner();return;}
        if(kit)for(auto* child=object.firstChild;child;child=child->sibling){
            if(child->templateClass!=0x9494&&child->templateClass!=0x9497)continue;
            demand(bool(services.directNetworkablePresent),"Kit destruction needs its weapon network-component query");
            if(services.directNetworkablePresent(*child)){
                demand(bool(services.unregisterKitWeapon),"Kit destruction needs its weapon network-manager deregistration");
                services.unregisterKitWeapon(*child);
            }
        }
        if(object.destroyed)return;
        detach();object.relative=matrix_identity_float4x4;object.updateFlags(1);
        services.destruction->enqueue(object);object.destroyed=true;
    }
    void teardown(){
        if(!allocated||released)return;
        // AreaObject D1 clears Setup+0x4c even when another area was more recently created.
        if(objective){
            auto& entries=services.objectiveManager->clientObjectives;
            const auto found=std::find(entries.begin(),entries.end(),&object);
            if(found!=entries.end())entries.erase(found);
            objective.reset();
        }
        if(constructed&&definition->area)*services.setupAreaObject=nullptr;
        object.dirtySpawnGroup={};
        if(supplyDepot){services.identities->removeSupplyDepot(identity);supplyDepot.reset();}
        sonar.reset();animationBindings.clear();skeleton.reset();soldier.reset();firearm.reset();
        if(spawner){unregisterSpawner();spawner.reset();}
        if(pco){if(services.pco.manager)services.pco.manager->remove(identity);pco.reset();}
        demand(!object.parent&&!object.firstChild&&!object.lod,"SimpleObject release needs original hierarchy cleanup");
        // SimpleObject destructor: response, physics, AI/weapon, sound, decal;
        // admitted static node manager removal is the original no-list branch.
        if(response){services.responses->removeObject(object);object.response=nullptr;object.collisionCache=nullptr;response.reset();}
        if(mobileResponse){services.responses->removeObject(object);object.response=nullptr;object.collisionCache=nullptr;
            demand(mobileResponse->references==2,"Dynamic response reference ownership changed");mobileResponse->references-=2;mobileResponse.reset();}
        if(pointResponse){services.responses->removeObject(object);object.response=nullptr;object.markResponseGeometryDirty={};
            demand(pointResponse->references==2,"Point response reference ownership changed");pointResponse->references-=2;pointResponse.reset();}
        if(mobilePhysics)originalRemoveDynamicPhysics140(mobilePhysics,*services.physics);
        if(pointPhysics)originalRemovePointPhysics143(pointPhysics,*services.physics);
        physics.reset();
        if(tail&&tail->sound){demand(bool(tail->sound->release),"Missing SoundObject release");tail->sound->release();tail->sound.reset();}
        // Base destructor clears manager memberships before unregistering ID;
        // its direct geometry reference is released afterwards.
        object.updateFlags(0,0x29838);
        services.identities->unregisterObject(identity);
        if(bound){services.world->unbindAfterObjectDeletion(object);bound=false;}
        // BObject's generic component-map destructor runs after unregistering
        // the object and before its direct geometry/physics references.
        if(armor){demand(armor->attached&&armor->references==1,"Armor component ownership changed");armor->stopParticles(services.armorParticles);armor->attached=false;--armor->references;armor.reset();}
        // BObject D2: generic component map at7fca58 precedes its direct
        // network field+68 release at7fca80, then the direct geometry fields.
        if(services.removeNetworkable)services.removeNetworkable(object);
        object.geometry=nullptr;geometry.reset();released=true;
    }
    void detach(){
        if(!object.parent)return;
        // PhysicsNode/StaticPhysicsNode::setParent(nullptr) is a no-op. The
        // graph helper owns the original response cache/chain invalidations.
        object.parent->removeChild(object);services.responses->addObject(object);
    }
    void immediateDestroy(){
        demand(allocated&&!released,"Immediate destroy needs live SimpleObject");
        if(spawnPoint)services.spawnPoints->removePoint(uint32_t(definition->spawnPoint->group),object);
        detach();
        if(lod){
            while(!lod->children.empty()){
                demand(bool(services.immediateDestroyChild),"LOD deletion requires its concrete child owners");
                auto* first=lod->children.front();services.immediateDestroyChild(*first);
                demand(lod->children.empty()||lod->children.front()!=first,"LOD child destruction did not detach its array entry");
            }
            object.lod=nullptr;lod.reset();
        }
        while(object.firstChild){
            demand(bool(services.immediateDestroyChild),"Composite deletion needs its actual child factory owner");
            auto* child=object.firstChild;services.immediateDestroyChild(*child);
            demand(object.firstChild!=child,"Child deletion did not detach its original graph node");
        }
        object.updateFlags(0,0x29c39);teardown();
    }
};
ObjectSimpleOwner136::ObjectSimpleOwner136(std::shared_ptr<const ObjectTemplateDeclaration> definition,ObjectSimpleServices136 services,bool derived)
    :impl_(std::make_unique<Impl>(std::move(definition),std::move(services),derived)){
    const auto& s=impl_->services;demand(s.identities&&s.world&&s.responses&&s.game&&s.traversal&&s.destruction,
        "SimpleObject requires the actual shared world/component/destruction owners");
}
ObjectSimpleOwner136::~ObjectSimpleOwner136(){
    // Cancellation/native ownership cleanup only; ordinary precache never
    // reaches this destructor in place of the explicit destroy queue phase.
    if(impl_->allocated&&!impl_->released){try{impl_->immediateDestroy();}catch(...){std::terminate();}}
}
void ObjectSimpleOwner136::construct(const std::function<void(ObjectNode&)>& onAllocated){impl_->construct(onAllocated);}
void ObjectSimpleOwner136::initialize(){impl_->initialize();}
void ObjectSimpleOwner136::stopEffect(){impl_->stopEffect();}
void ObjectSimpleOwner136::removePlayingEmitter(){impl_->removePlayingEmitter();}
ObjectSpring151* ObjectSimpleOwner136::spring()const{return impl_->spring?&*impl_->spring:nullptr;}
void ObjectSimpleOwner136::playSonar(std::optional<float> modifier){
    if(!impl_->tail||!impl_->tail->sound)return;
    auto& sound=*impl_->tail->sound;
    if(modifier)sound.setModifier(0,*modifier);
    sound.play();
}
VehicleSonarState* ObjectSimpleOwner136::sonar()const{return impl_->sonar?&*impl_->sonar:nullptr;}
const ClientSupplyDepot* ObjectSimpleOwner136::supplyDepot()const{return impl_->supplyDepot?&*impl_->supplyDepot:nullptr;}
const RemoteFlagBaseState* ObjectSimpleOwner136::flagBase()const{return impl_->flagBase?&*impl_->flagBase:nullptr;}
const RemoteFlagState* ObjectSimpleOwner136::flag()const{return impl_->flag?&*impl_->flag:nullptr;}
ObjectKitItem151* ObjectSimpleOwner136::flagItem()const{return impl_->flagItem?&*impl_->flagItem:nullptr;}
const ObjectSpawnPoint153* ObjectSimpleOwner136::spawnPoint()const{return impl_->spawnPoint?&*impl_->spawnPoint:nullptr;}
void ObjectSimpleOwner136::startEffect(){impl_->startEffect();}
void ObjectSimpleOwner136::addPlayingEmitter(){impl_->addPlayingEmitter();}
void ObjectSimpleOwner136::destroy(){
    impl_->destroy();
}
void ObjectSimpleOwner136::immediateDestroy(){
    impl_->immediateDestroy();
}
void ObjectSimpleOwner136::resetPhysics(){
    demand(impl_->constructed&&!impl_->released,"Physics reset needs actual live components");
    if(auto* node=impl_->mobilePhysics.get()){
        node->linear.velocity=node->linear.acceleration=node->linear.friction=node->linear.rotationalFriction={0,0,0};
        node->rotationalSpeed=node->rotationalAcceleration={0,0,0};node->linear.frictionCount=0;
    }else if(auto* node=impl_->pointPhysics.get())node->linear.velocity=node->linear.acceleration={0,0,0};
    if(auto* response=impl_->mobileResponse.get()){
        auto& contact=response->contacts;contact.meanNormal=contact.meanPoint=contact.meanVelocity={0,0,0};contact.count=0;
        contact.penetrationCorrection=contact.normalVelocityCorrection=contact.supportNormal=contact.surfaceSpeed={0,0,0};
        response->positionalAdjusts={0,0,0};
    }else if(impl_->pointResponse)impl_->pointResponse->reset();
    // Static node/response reset virtuals are empty. None of these operations
    // changes pose, sleepiness, material/grip, cache state or manager membership.
}
ObjectPcoConstruction143* ObjectSimpleOwner136::pco()const{return impl_->pco?&*impl_->pco:nullptr;}
ObjectNode* ObjectSimpleOwner136::allocatedObject()const{return impl_->allocated?&impl_->object:nullptr;}
ObjectiveState161* ObjectSimpleOwner136::objective()const{return impl_->objective?&*impl_->objective:nullptr;}
float ObjectSimpleOwner136::initialObjectiveCompletion()const{
    auto* state=objective();demand(state,"Objective completion needs its actual state");
    const auto& definition=*impl_->definition;
    if(definition.templateClass==0x94bb){
        demand(bool(impl_->services.objectiveAttackerTicketsMod),"TimerObjective needs the configured attacker ticket modifier");
        const auto duration=.01f*(definition.objective->timeLimit*float(impl_->services.objectiveAttackerTicketsMod()));
        const auto fraction=state->timer/duration;
        state->completion=fraction<1.f?fraction:1.f;
    }else if(definition.templateClass==0x94b8){
        // Client-side ObjectSpawner slots stay empty. Server-announced
        // objectives register with the manager, independently of those slots.
        state->completion=0;
    }
    return state->completion;
}
RemoteControlPointState* ObjectSimpleOwner136::controlPoint()const{
    return impl_->controlPoint?&*impl_->controlPoint:nullptr;
}
void ObjectSimpleOwner136::setControlPointTeam(int32_t team){
    demand(impl_->controlPoint.has_value(),"Team change requires a constructed ControlPoint");
    if(impl_->definition->controlPoint->unableToChangeTeam)return;
    // ControlPoint::setTeam calls the HUD before writing the new owner.
    // An initial team of -1 skips the announcement, including on late join.
    auto& point=*impl_->controlPoint;
    if(point.team!=-1&&impl_->services.controlPointTeamSet)
        impl_->services.controlPointTeamSet(*impl_->definition->controlPoint,point.index,point.team,team);
    point.team=team;
    impl_->selectFlagGeometry();
}
const std::string& ObjectSimpleOwner136::name()const{return impl_->instanceName;}
void ObjectSimpleOwner136::setName(const std::string& name){
    auto& node=object();
    if(!impl_->instanceName.empty())node.updateFlags(0,0x8000);
    impl_->instanceName=name;
    node.updateFlags(0x8000);
}
ObjectNode& ObjectSimpleOwner136::object()const{demand(impl_->constructed&&!impl_->released,"SimpleObject is not live");return impl_->object;}
void ObjectSimpleOwner136::playEffectOnObjectSpawner()const{
    const auto& s=*impl_;
    demand(s.spawner&&!s.released,"Spawner effects require the live original ObjectSpawner");
    if(!s.spawner->effect)return;
    demand(bool(s.services.effects.particlesDisabled),"Detached effects require the particle setting");
    if(s.services.effects.particlesDisabled())return;
    demand(bool(s.services.playSpawnerEffect),"Detached spawner effect requires its Game::playEffect presenter");
    s.services.playSpawnerEffect(*s.spawner->effect,impl_->object.worldPosition());
}
int32_t ObjectSimpleOwner136::spawnerTeam()const{
    demand(impl_->spawner&&!impl_->released,"Team requires a live ObjectSpawner");return impl_->spawner->team;
}
std::optional<int32_t> ObjectSimpleOwner136::spawnerStartingTeam()const{
    demand(impl_->spawner&&!impl_->released,"Starting team requires a live ObjectSpawner");return impl_->spawner->startingTeam;
}
void ObjectSimpleOwner136::setSpawnerTeam(int32_t team,std::optional<uint8_t> gameStatus){
    demand(impl_->spawner&&!impl_->released,"Team assignment requires a live ObjectSpawner");
    auto& spawner=*impl_->spawner;
    spawner.team=team;
    if(gameStatus==3){
        spawner.startingTeam=team;
        spawner.delay=-1;
    }else if(!gameStatus){
        // The client constructor can leave Game +0x58 unwritten until the
        // first status message. Keep only values common to both original branches.
        if(spawner.startingTeam!=team)spawner.startingTeam.reset();
        if(spawner.delay!=-1.f)spawner.delay.reset();
    }
}
void ObjectSimpleOwner136::setSpawnerGroup(int32_t group){
    demand(impl_->spawner&&!impl_->released,"Spawner group requires its live ObjectSpawner");
    if(group>0){
        demand(impl_->services.spawnPoints,"Spawner registration requires the level's spawn manager");
        impl_->services.spawnPoints->addObjectSpawner(uint32_t(group),impl_->identity.id);
    }
    impl_->spawner->group=group;
}
const ObjectIdentityEntry* ObjectSimpleOwner136::identity()const{return impl_->allocated?&impl_->identity:nullptr;}
StaticObjectResponse* ObjectSimpleOwner136::response()const{return impl_->response.get();}
DynamicObjectResponse140* ObjectSimpleOwner136::dynamicResponse()const{return impl_->mobileResponse.get();}
PointObjectResponse143* ObjectSimpleOwner136::pointResponse()const{return impl_->pointResponse.get();}
ObjectResponseRegistration* ObjectSimpleOwner136::responseRegistration()const{return impl_->pointResponse?&impl_->pointResponse->registration:impl_->mobileResponse?&impl_->mobileResponse->registration:impl_->response?&impl_->response->registration:nullptr;}
DynamicPhysicsConstruction140* ObjectSimpleOwner136::dynamicPhysics()const{return impl_->mobilePhysics.get();}
PointPhysicsConstruction140* ObjectSimpleOwner136::pointPhysics()const{return impl_->pointPhysics.get();}
void ObjectSimpleOwner136::advanceClientRotation(V3 input,float seconds,std::optional<V3> velocity,bool recenter){
    impl_->advanceRotation(input,seconds,velocity,recenter);
}
bool ObjectSimpleOwner136::destroyedByDamage()const{return impl_->tail&&impl_->tail->destroyedBytes[0];}
bool ObjectSimpleOwner136::criticallyDamaged()const{return impl_->tail&&impl_->tail->destroyedBytes[1];}
ObjectRotationalConstruction149* ObjectSimpleOwner136::rotational()const{return impl_->rotational?&*impl_->rotational:nullptr;}
PassiveVehicleFloater* ObjectSimpleOwner136::floater()const{return impl_->floater?&*impl_->floater:nullptr;}
ObjectLandingGear153* ObjectSimpleOwner136::landingGear()const{return impl_->landingGear?&*impl_->landingGear:nullptr;}
const M4& ObjectSimpleOwner136::wingRestPose()const{return impl_->clientRotation->authored;}
PassiveVehicleWing* ObjectSimpleOwner136::wing()const{return impl_->wing?&*impl_->wing:nullptr;}
void ObjectSimpleOwner136::sampleEngineSound(const EngineSoundInput& sample)const{
    if(const auto& sound=impl_->tail->sound;sound&&sound->sampleEngine)sound->sampleEngine(sample);
}
ObjectEngineState* ObjectSimpleOwner136::engine()const{return impl_->engine?&*impl_->engine:nullptr;}
const ObjectArmorConstruction141* ObjectSimpleOwner136::armor()const{return impl_->armor.get();}
ArmorState* ObjectSimpleOwner136::directArmorState(){return impl_->armor?&impl_->armor->state:nullptr;}
const ObjectEffectConstruction141* ObjectSimpleOwner136::effect()const{return impl_->effect?&*impl_->effect:nullptr;}
const ObjectEmitterConstruction141* ObjectSimpleOwner136::emitter()const{return impl_->emitter?&*impl_->emitter:nullptr;}
ObjectProjectileConstruction143* ObjectSimpleOwner136::projectile()const{return impl_->projectile?&*impl_->projectile:nullptr;}
ObjectStationCamera150* ObjectSimpleOwner136::camera()const{return impl_->camera?&*impl_->camera:nullptr;}
const SkinnedMesh* ObjectSimpleOwner136::skinnedMesh()const{return impl_->geometry?impl_->geometry->skinnedMesh.get():nullptr;}
const SkeletalPose* ObjectSimpleOwner136::skeleton()const{return impl_->skeleton.get();}
const AnimationInstance* ObjectSimpleOwner136::animationInstance()const{return impl_->animation?&*impl_->animation:nullptr;}
void ObjectSimpleOwner136::selectSoldierParachutePose(const char* suffix){
    const auto& graph=definition()->soldierSkeleton->animations;
    if(!graph)return;
    auto& machines=soldier()->stateMachines;
    for(size_t i=0;i<machines.size();++i){
        const auto id=graph->find(std::string(i?"Ub_":"Lb_")+suffix);
        if(id>=0&&machines[i])machines[i]->setCurrent(id);
    }
}
void ObjectSimpleOwner136::setSoldierWornPartActive(bool firing){
    for(const auto& worn:impl_->soldier->wornParts){
        if(auto* member=impl_->services.simpleOwner(*worn.object)){
            if(auto* part=member->activeWornPart()){
                part->mode=firing?0:1;
                break; // BFSoldierNetworkable reads the first active part.
            }
        }
    }
}
void ObjectSimpleOwner136::setSoldierParachuting(bool open){
    auto& life=*soldier();
    if(bool(life.stateBits&0x10)==open)return;
    if(open)life.stateBits|=0x10;else life.stateBits&=~0x10u;
    if(!life.parachute||(!dynamicPhysics()&&!pointPhysics()))return;
    const auto& skeleton=*definition()->soldierSkeleton;
    const float drag=open?skeleton.parachuteDrag:definition()->simplePhysics.drag;
    if(auto* dynamic=dynamicPhysics())dynamic->drag=drag;
    if(auto* point=pointPhysics())point->drag=drag;
    life.parachute->updateFlags(open?0:1,open?1:0);
    if(open&&skeleton.animations&&impl_->services.simpleOwner){
        auto* canopy=impl_->services.simpleOwner(*life.parachute);
        if(canopy&&canopy->definition()->animated){
            const auto id=skeleton.animations->find("OpenParachute");
            if(id>=0)canopy->selectAnimatedState(skeleton.animations,id);
        }
    }
    selectSoldierParachutePose(open?"ParachuteOpen":life.dead?"ParachuteDeadHitGround":"ParachuteHitGround");
}
void ObjectSimpleOwner136::selectAnimatedState(std::shared_ptr<const AnimationStates> graph,int id){
    demand(impl_->definition->animated&&graph,"Animation selection requires the original template and state manager");
    impl_->selectAnimatedState(std::move(graph),id);
}
const BoneAnimation& ObjectSimpleOwner136::animationClip(const std::string& path)const{
    demand(bool(impl_->services.animationClip),"Soldier sampling requires its level animation resources");
    return impl_->services.animationClip(path);
}
const ObjectProjectileConstructionServices143& ObjectSimpleOwner136::projectileServices()const{return impl_->services.projectile;}
void ObjectSimpleOwner136::playProjectileSound(bool start){
    demand(impl_->projectile.has_value(),"Projectile audio requires its own sound object");
    if(const auto& sound=impl_->tail->sound){
        const auto& action=start?sound->play:sound->stop;
        demand(bool(action),"Projectile sound operation is unbound");action();
    }
}
bool ObjectSimpleOwner136::playSoldierVoice(unsigned patch){
    if(!impl_->soldier||!impl_->tail)return false;
    const auto& sound=impl_->tail->sound;
    return sound&&sound->playPatch&&sound->playPatch(23,patch);
}
void ObjectSimpleOwner136::stageSoldierSoundContact(uint32_t material,float normalY){
    if(impl_->soldierSound)impl_->soldierSound->contact(material,normalY,false);
}
bool ObjectSimpleOwner136::triggerSoldierRefillSound(){
    auto& s=*impl_;auto* soldier=s.soldier.get();
    if(!soldier||!s.tail||!s.tail->sound||!s.tail->sound->playPerformance)return false;
    if(!originalSoldierRefillSoundDue(soldier->refillSoundElapsed))return false;
    // SoldierSound::update stops the falling performance for non-fall events.
    s.tail->sound->playPerformance(16,true);
    return s.tail->sound->playPerformance(25,false);
}
void ObjectSimpleOwner136::bindHandheldToHand(const simd::float4x4& hand){
    const auto& source=impl_->definition->animated;
    if(!source||!source->useSkeletonPartAsMain||!impl_->skeleton||impl_->skeleton->bones.size()<2)return;
    auto& pose=*impl_->skeleton;pose.bones[0].local=hand;
    originalSetObjectRelativeTransformation(impl_->object,animatedBundleMainRoot(hand,pose.bones[1].local));
}
void ObjectSimpleOwner136::bindSoldierBones(const SkeletalPose& parent,size_t first,unsigned count,float seconds){
    demand(impl_->skeleton&&impl_->definition->animated,"Soldier bone binding requires an AnimatedBundle skeleton");
    bindAnimatedBundleSoldierBones(*impl_->skeleton,parent,first,count);
    animatedVisualUpdate(seconds);
}
void ObjectSimpleOwner136::animatedVisualUpdate(float seconds){
    demand(bool(impl_->definition->animated),"Visual update requires the AnimatedBundle constructor");
    impl_->animatedVisualUpdate(seconds);
}
ObjectProjectileConstruction143* ObjectSimpleOwner136::projectileState(){return impl_->projectile?&*impl_->projectile:nullptr;}
std::shared_ptr<const ObjectTemplateDeclaration> ObjectSimpleOwner136::definition()const{return impl_->definition;}
ObjectNode* ObjectSimpleOwner136::linkedEntryPco()const{return impl_->linkedEntryPco;}
void ObjectSimpleOwner136::attachLodChild(ObjectSimpleOwner136& child){
    auto& parent=*impl_;auto& owner=*child.impl_;
    ObjectLodAttachmentServices callbacks;
    callbacks.setPhysicsParent=[&](ObjectNode&,ObjectNode&){
        // All three recovered setParent virtuals (36680, 384f4 and 40280)
        // return immediately. The direct component lookups must succeed.
        demand((owner.physics||owner.mobilePhysics||owner.pointPhysics)&&
               (parent.physics||parent.mobilePhysics||parent.pointPhysics),"Missing LOD physics component");
    };
    callbacks.resetParentResponse=originalInvalidateLodResponse;
    callbacks.resetChildResponseIfPresent=originalInvalidateLodResponse;
    callbacks.removeResponse=[&](ObjectNode& object){parent.services.responses->removeObject(object);};
    originalAttachLodChild(parent.object,owner.object,callbacks);
}
void ObjectSimpleOwner136::setChildId(int8_t value){demand(impl_->allocated&&!impl_->released,"Child ID needs a constructed base");impl_->childId=value;}
std::optional<int8_t> ObjectSimpleOwner136::childId()const{return impl_->childId;}
void ObjectSimpleOwner136::setNetworkByte(uint8_t value){demand(impl_->allocated&&!impl_->released,"Network byte needs a constructed base");impl_->networkByte=value;}
std::optional<uint8_t> ObjectSimpleOwner136::networkByte()const{return impl_->networkByte;}
bool ObjectSimpleOwner136::initialized()const{return impl_->initialized;}
bool ObjectSimpleOwner136::released()const{return impl_->released;}
ObjectPrecacheInstance136 ObjectSimpleOwner136::precacheInstance(){
    return {&object(),[this]{initialize();},[this]{destroy();},[this]{return impl_->definition->templateClass;},{}};
}
const std::vector<std::pair<ObjectNode*,int>>& ObjectSimpleOwner136::animationBindings()const{return impl_->animationBindings;}
ObjectFirearmLife151* ObjectSimpleOwner136::firearm()const{return impl_->firearm?&*impl_->firearm:nullptr;}
ObjectSoldierLife151* ObjectSimpleOwner136::soldier()const{return impl_->soldier.get();}
ActiveKitState* ObjectSimpleOwner136::activeWornPart()const{return impl_->activeWornPart?&*impl_->activeWornPart:nullptr;}
ObjectKitItem151* ObjectSimpleOwner136::kitItem()const{return impl_->kit?&*impl_->kit:nullptr;}
void ObjectSimpleOwner136::setKitPartTeam(int team){
    const auto& part=impl_->definition->kitPart;demand(bool(part),"Team geometry requires an actual KitPart");
    impl_->kitPartTeam=team;
    auto it=part->teamGeometry.find(team);
    if(it==part->teamGeometry.end())it=part->teamGeometry.find(0);
    if(it!=part->teamGeometry.end()){
        demand(bool(impl_->services.createGeometry),"KitPart team geometry requires the level geometry manager");
        if(auto next=impl_->services.createGeometry(it->second))originalSetSimpleObjectGeometry(object(),impl_->geometry,std::move(next));
    }
}
float ObjectSimpleOwner136::sampleProjectileLifetime()const{
    demand(impl_->services.random&&impl_->definition->projectile,"Projectile lifetime requires its level random owner");
    return impl_->services.random->sample(impl_->definition->projectile->lifetime);
}
StandardMeshInstance* ObjectSimpleOwner136::geometryInstance()const{return impl_->geometry.get();}
}
