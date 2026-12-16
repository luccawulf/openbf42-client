// SPDX-License-Identifier: GPL-3.0-or-later
#include "remote_actor_world143.hpp"
#include "remote_aircraft_prediction175.hpp"
#include "collision_transform.hpp"
#include "remote_vehicle_body175.hpp"
#include "object_kit151.hpp"
#include "soldier_kit_world.hpp"
#include "object_soldier151.hpp"
#include "player.hpp"
#include "soldier_frame.hpp"
#include "soldier_geometry151.hpp"
#include "soldier_look.hpp"
#include "soldier_parachute.hpp"
#include "soldier_motion.hpp"
#include "soldier_object.hpp"
#include "soldier_orientation.hpp"
#include "soldier_stance.hpp"
#include "soldier_swim.hpp"
#include "soldier_terrain.hpp"
#include "gameplay_audio.hpp"

namespace bf {
#include "remote_soldier_ladder178.inc"
void RemoteActorWorld143::presentVehicleSoldierContact(ObjectNode& node,ObjectNode& other,const ObjectContact& contact){
    if(!vehicleSoldierImpact||node.parent||contact.firstMaterial==37||contact.secondMaterial==37||contact.secondMaterial==99)return;
    auto* vehicle=groundCollisionOwner(other.root());
    if(!vehicle||!vehicle->definition()->pco||vehicle->soldier())return;
    auto* actor=owner(node);
    auto* life=actor->soldier();
    auto* armor=actor->directArmorState();
    const auto id=reinterpret_cast<uintptr_t>(&other);
    if(!armor||life->exitCollisionWindow.matches(other)||armor->collisions.contains(id))return;
    auto c=contact;
    if(life->stateBits&0x10)c.velocity={};
    vehicleSoldierImpact(c);
    armor->collisions.add(id);
}
RemoteActorWorld143::GroundInput RemoteActorWorld143::groundInput(ObjectNode& node,const AiPlayerInput& input,std::optional<uint32_t> priorFlags)const{
    const auto& life=*soldierLife(node);
    const auto& lower=life.stateMachines[0];const auto& upper=life.stateMachines[1];
    if(!lower)return {};
    const uint32_t flags=priorFlags.value_or(lower->flags());
    auto support=life.groundSupport;support.flags=life.stateBits;
    const float jump=soldierJumpAction((lower->flags()&8)?0.f:input.get(9),flags,support,[&]{
        return soldierSoundTrigger(false,[&]{return upper?upper->sound():0;},[&]{return lower->sound();});
    });
    return {flags,jump,{},false};
}
bool RemoteActorWorld143::advanceGroundInfantry(ObjectNode& node,const Terrain& terrain,const AiPlayerInput& input,GroundInput before,
        const std::array<float,3>& scales,const std::function<ObjectSimpleOwner136*(ObjectNode&)>& placedOwner,bool presentContacts,
        const std::function<void()>& updateSoldier,bool networkPosition,const RemoteFlightPose175* exitAircraft){
    auto* held=owner(node);
    auto* life=held?held->soldier():nullptr;
    auto* physical=held?held->dynamicPhysics():nullptr;
    auto* response=held?held->dynamicResponse():nullptr;
    if(!life||!life->stateMachines[0]||!physical||!response||!framesBeforeSleep_||node.parent||
        node.flags&1||!(node.flags&0x200)||life->dead)return false;
    const auto& lower=*life->stateMachines[0];
    if((before.priorPoseFlags&16)&&!before.ladderForward&&!before.leftLadder)return false; // Await an actual selected contact.
    const auto geometry=life->hitGeometry.lock();
    const auto& skeleton=*held->definition()->soldierSkeleton;
    if(!geometry||!skeleton.turnAngles||!skeleton.pointAngles||!node.geometry||!node.geometry->localBounds||
        simd::any(physical->centerOfMassOffset!=V3{})||simd::any(physical->rotationalAcceleration!=V3{})||
        simd::any(physical->linear.rotationalFriction!=V3{}))return false;
    const auto previous=node.worldTransform();
    const V3 start=previous.columns[3].xyz;
    simd::float3x3 basis{previous.columns[0].xyz,previous.columns[1].xyz,previous.columns[2].xyz};
    const auto angles=*skeleton.turnAngles,points=*skeleton.pointAngles;
    const SoldierLookLimits limits{angles.x,angles.y,points.x,points.y};
    const float fps=simulationFps_,dt=1.f/fps;
    const bool open=life->stateBits&0x10;
    const float forward=open?0.f:input.get(3),strafe=open?0.f:input.get(0),fire=input.get(8);
    SoldierLook look{life->verticalLook,life->horizontalLook};
    AnimationInput lookInput;
    const auto turn=look.beforeTransitions(sanitizeSoldierLookAxis(input.get(4))*before.lookScale,forward,strafe,fire,dt,fps,limits,lookInput);
    const V3 cachedForward=before.ladderForward.value_or(basis.columns[2]);
    const bool vietnam=skeleton.animations&&skeleton.animations->vietnamSoldierPhysics;
    const bool scaleMovement=!vietnam||(before.priorPoseFlags&0x18);
    const float forwardInput=scaleMovement?forward*scales[0]:forward,strafeInput=scaleMovement?strafe*scales[2]:strafe;
    basis=look.afterTransitions(basis,turn*scales[1],sanitizeSoldierLookAxis(input.get(5))*before.lookScale,
        forwardInput,strafeInput,fire,dt,fps,limits);
    SoldierMotion motion{int(int8_t(life->motionBytes>>8)),int(int8_t(life->motionBytes&255)),life->stanceBlend};
    motion.advance(forwardInput,strafeInput,vietnam);
    const float movementScale=life->groundSupport.obstacleContact?skeleton.slowDownMod:1.f;
    const V3 request=vietnam?motion.vietnamWorldVelocity(cachedForward,basis.columns[0],soldierPose(lower.flags()),input.test(12),before.priorPoseFlags,movementScale,dt):
        motion.worldVelocity(cachedForward,basis.columns[0],soldierPose(lower.flags()),input.test(12),1,scales[0],movementScale);
    RootSoldierFrame frame(node,response->permanentGrip(),physical->sleepiness);
    frame.physics=physical->linear;frame.response=response->contacts;frame.support=life->groundSupport;
    // getStateBits/setStateBits and the input/collision paths share +0x3f6.
    frame.support.obstacleContact=false;
    frame.support.flags=life->stateBits;
    frame.support.flags&=~0xfu;
    if(motion.forwardState>0)frame.support.flags|=1;
    if(motion.forwardState<0)frame.support.flags|=2;
    if(motion.strafeState<0)frame.support.flags|=4;
    if(motion.strafeState>0)frame.support.flags|=8;
    if((before.priorPoseFlags&0x40)&&!motion.forwardState)frame.support.flags&=~0xfu;
    frame.underWater=physical->underwater;
    if(before.ladderForward)frame.physics.velocity=request;
    else{
        if(before.jumpAction!=0)applyRootSoldierJumpRequest(frame,request,fps);
        else applyRootSoldierLandRequest(frame,request);
        if(before.priorPoseFlags&8)applyRootSoldierSwimRequest(frame,request);
    }
    for(const auto& part:life->wornParts){
        auto* member=owner(*part.object);
        if(auto* active=member->activeWornPart()){
            const auto acceleration=active->advance(*member->definition()->kitPart->active,activeKitActions(input),before.priorPoseFlags,[&]{
                const V3 up{0,5,0};
                GridSegmentResults hits;world_->collisionQuad().querySegment(start,up,hits);
                queryBinSegment(world_->collisionBinary().root(),start,up,hits);sortGridSegmentResults(hits,dropSort_);
                return !originalRootObjectIntersection(start,up,hits,traversal_,[&](ObjectNode& object){return &object.root()!=&node;});
            });
            if(simd_length_squared(acceleration)>1.f)frame.physics.acceleration+=originalTransformDirection(previous,acceleration);
        }
    }
    frame.support.finishInput(dt);
    basis=advanceAliveSoldierOrientation(basis,lower.flags(),frame.support.terrain,frame.support.normal,
        [&]{return terrain.collisionNormalAt(start.x,start.z);});
    auto pose=previous;
    for(unsigned i=0;i<3;++i)pose.columns[i].xyz=basis.columns[i];
    node.setRootAbsoluteTransformation(pose);
    if(open){
        frame.support.flags&=~0x40u;
        if(soldierParachuteLanding(frame.physics.velocity.y)){
            held->setSoldierParachuting(false);
            frame.support.flags&=~0x10u;
        }
    }else if(lower.name()=="Lb_ParachuteFall"&&soldierParachuteLanding(frame.physics.velocity.y)){
        held->selectSoldierParachutePose("ParachuteHitGround");
    }
    updateSoldier(); // Pose camera (ordinary ticks only) and swimming precede integration.
    const bool canopy=frame.support.flags&0x10,falling=lower.name()=="Lb_ParachuteFall";
    frame.support.flags&=~0x2000u;
    if(!canopy&&falling)frame.support.flags|=0x2000;
    if(canopy||falling){
        std::optional<V3> cameraForward;
        if(!canopy){
            if(auto* camera=held->pco()->selectedCamera()){
                const auto view=originalMatrixMultiply(look.cameraRelative(camera->relativeTransform().columns[3].xyz),pose);
                cameraForward=view.columns[2].xyz;
            }
        }
        const SoldierParachuteSettings parachute{held->definition()->simplePhysics.drag,skeleton.parachuteDrag,skeleton.parachuteSpeed};
        if(auto force=soldierParachuteAcceleration(parachute,canopy,falling,basis.columns[2],cameraForward))
            frame.physics.acceleration+=*force;
    }
    const float gravityModifier=before.ladderForward?0.f:1.f;
    const auto publish=[&]{
        physical->linear=frame.physics;physical->sleepiness=frame.sleepiness;physical->gravityModifier=gravityModifier;
        physical->underwater=frame.underWater;
        response->contacts=frame.response;
        life->groundSupport=frame.support;life->stateBits=frame.support.flags;
        life->motionBytes=(uint16_t(uint8_t(motion.forwardState))<<8)|uint8_t(motion.strafeState);
        life->stanceBlend=motion.stance;
        life->verticalLook=look.pitch;life->horizontalLook=look.yaw;
    };
    // updatePlayers runs input and handleUpdate before the +0x1e4 tests in
    // updatePlayersPhysics/Collisions. The later predict() handles position.
    // handleCorrection calls mobile physics and collision directly for replay.
    if(networkPosition){publish();return true;}
    const auto bounds=node.geometry->localBounds();
    const SoldierNodeParameters parameters{fps,Player::gravity,gravityModifier,physical->drag,physical->mass,physicsWind(),framesBeforeSleep_(),bounds};
    integrateRootSoldierFrame(frame,parameters);
    world_->drainGrid();responses_->resetCollisionCheck();
    const auto stamp=responses_->collisionCheckedCounter();
    const auto resolve=[&](ObjectNode& candidate){
        if(auto* component=owner(candidate))return component;
        return placedOwner?placedOwner(candidate):nullptr;
    };
    const auto material=[&](uint32_t id){
        auto& manager=runtime_.materials();auto* m=manager.getMaterialPtr(id);
        if(!m)m=manager.getMaterialPtr(0);
        return m?ContactMaterial{m->friction,m->elasticity,m->resistance}:ContactMaterial{1,1,1};
    };
    const auto tangent=[&](V3 p){return rootTangentSpeed(p,node.worldPosition(),frame.physics.velocity,{});};
    const auto impulse=[&](const ObjectContact& c){
        frame.response.accumulate(c.relativePoint,c.velocity,c.normal,material(c.firstMaterial),material(c.secondMaterial),c.penetration);
    };
    bool unsupported=false;
    std::optional<std::pair<uint32_t,float>> soundContact;
    const auto rememberContact=[&](uint32_t id,float normalY){
        if(presentContacts&&!(lower.flags()&8)&&double(normalY)>.65&&(!soundContact||runtime_.soldierSounds().materials.count(id)))
            soundContact=std::make_pair(id,normalY);
    };
    TerrainIntersectionMean intersection;
    bool wroteIntersection=false;
    SoldierFrameCalls calls;
    calls.objectContacts=[&](float step){
        const float radius=node.boundingRadius(traversal_);
        const auto sphere=collisionCandidateRequest(node.worldPosition(),radius,frame.physics.velocity,step,false);
        CandidateScratch candidates;
        queryCollisionSphereGrid(world_->collisionBinary().root(),world_->collisionQuad(),*sphere,candidates.objects);
        // On exit the aircraft switches to ghost updates. During correction
        // the soldier may still be replaying inputs from the pilot's history.
        // A single received pose cannot stand in for every one of those ticks.
        // Look up the displaced candidate without moving the actual grid node.
        if(exitAircraft&&life->exitCollisionWindow.matches(*exitAircraft->root)){
            auto& plane=*exitAircraft->root;
            auto query=*sphere;
            query.origin+=plane.worldPosition()-exitAircraft->pose.columns[3].xyz;
            GridResults moved;
            queryCollisionSphereGrid(world_->collisionBinary().root(),world_->collisionQuad(),query,moved);
            for(auto* item:moved)if(&item->owner->root()==&plane&&
                std::find(candidates.objects.begin(),candidates.objects.end(),item)==candidates.objects.end())
                candidates.objects.push_back(item);
        }else exitAircraft=nullptr;
        const auto id=reinterpret_cast<uintptr_t>(&node);
        CollisionObjectState source{id,{id,radius,true,true,true,frame.sleeping(),frame.physics.velocity},
            node.worldPosition(),radius,node.flags,response->collisionGroups(),frame.checkedStamp,false};
        visitCandidateResponses(candidates,traversal_,[&](ObjectNode& object){
            auto& root=object.root();
            if(&root==&node||unsupported)return;
            auto* other=resolve(object);auto* rootOwner=resolve(root);
            if(!other||!rootOwner){unsupported=true;return;}
            auto* fixed=other->response();auto* dynamic=other->dynamicResponse();
            auto* rootPhysics=rootOwner->dynamicPhysics();
            // Against a nonsoldier root the local soldier is always the
            // sweep source. 0x3b99c..0x3b9c8 checks the other object's own
            // template. A projectile can carry a separate collidable child.
            if(object.templateClass==0x9495&&!rootOwner->soldier())return;
            if(!fixed&&!dynamic){unsupported=true;return;}
            const auto* flight=exitAircraft&&exitAircraft->root==&root?exitAircraft:nullptr;
            auto targetPose=object.worldTransform();
            if(flight){
                targetPose=&root==&object?flight->pose:originalMatrixMultiply(
                    originalMatrixMultiply(targetPose,originalRigidInverse(root.worldTransform())),flight->pose);
            }
            const auto otherVelocity=flight?flight->velocity:rootPhysics?rootPhysics->linear.velocity:V3{};
            CollisionObjectState target{reinterpret_cast<uintptr_t>(&object),
                {reinterpret_cast<uintptr_t>(&root),root.boundingRadius(traversal_),bool(rootOwner->soldier()),true,
                    bool(rootPhysics),rootPhysics&&rootPhysics->sleepiness<=0,otherVelocity},
                targetPose.columns[3].xyz,object.boundingRadius(traversal_),object.flags,
                fixed?fixed->collisionGroups():dynamic->collisionGroups(),dynamic?dynamic->collisionChecked:0,bool(fixed)};
            ObjectPairCalls pair;
            pair.selectVertices=[&](PairSide side,uint8_t lod){
                auto& cache=side==PairSide::Source?response->cache:fixed?fixed->cache:dynamic->cache;
                auto* vertices=cache.getVertices(lod,traversal_);
                return vertices?vertices->vertexCount:std::function<uint32_t()>{};
            };
            pair.check=[&](PairSide side,float seconds,float fraction){
                if(other->soldier()){
                    const auto* targetBody=other->dynamicPhysics();
                    if(!targetBody){unsupported=true;return;}
                    SoldierPairBody local{node.worldPosition(),frame.physics.velocity,false};
                    SoldierPairBody peer{object.worldPosition(),targetBody->linear.velocity,bool(object.parent)};
                    const auto delta=side==PairSide::Source?soldierPairSeparation(local,peer).first:
                        soldierPairSeparation(peer,local).second;
                    if(delta){
                        node.setPhysicsPosition(node.worldPosition()+*delta);
                        frame.physics.position=node.worldPosition();
                    }
                    return;
                }
                if(side!=PairSide::Source){unsupported=true;return;}
                if(object.templateClass==0x9495)return;
                auto& cache=fixed?fixed->cache:dynamic->cache;
                auto* faces=cache.getFaces(objectFaceCollisionLod(radius,true),traversal_);
                if(!faces)return;
                SoldierObjectCalls hit;
                hit.query=[&](V3 from,V3 direction,uint32_t filter)->std::optional<ObjectGeometryHit>{
                    const auto found=faces->query(targetPose,from,direction,filter);if(!found)return {};
                    return ObjectGeometryHit{found->point,found->normal,found->normalDistance,found->segmentDistance,found->material};
                };
                hit.firstPosition=[&]{return node.worldPosition();};hit.secondPosition=[&]()->V3{return targetPose.columns[3].xyz;};
                hit.firstTangentSpeed=tangent;
                hit.secondTangentSpeed=[&](V3 point){
                    if(flight)return rootTangentSpeed(point,flight->pose.columns[3].xyz,otherVelocity,flight->spin);
                    return rootPhysics?rootTangentSpeed(point,root.worldPosition(),otherVelocity,rootPhysics->rotationalSpeed):V3{};
                };
                hit.firstCollision=[&](const ObjectContact& c){
                    if(c.secondMaterial==99)return true; // Server hazard branch precedes sound and obstacle handling.
                    rememberContact(c.secondMaterial,c.normal.y);
                    if(other->definition()->obstacleDamage){
                        frame.support.obstacleContact=true;
                        other->startEffect(); // Message 0 to the contacted obstacle's bundle, including on replay.
                        return false;
                    }
                    if(presentContacts)presentVehicleSoldierContact(node,object,c);
                    if(target.groups&4)contactLadder(node,*other,c.secondMaterial);
                    frame.support.collision(frame.response,c.normal,false,c.secondMaterial);
                    return true;
                };
                hit.secondCollision=[&](const ObjectContact&){return object.templateClass!=0x94af;};
                hit.firstImpulse=impulse;
                hit.secondImpulse=[](const ObjectContact&){}; // The server simulates the other body.
                const auto share=dynamic&&rootPhysics?objectMassResponseShares(physical->mass,rootPhysics->mass,fraction):
                    ObjectResponseShares{fraction,0};
                visitSoldierObjectContacts(geometry->points,{node.worldPosition(),node.worldPosition(),frame.physics.velocity,otherVelocity,
                    basis,seconds,share,true,bool(dynamic)},hit);
            };
            dispatchObjectPair(source,target,step,stamp,pair);
        });
    };
    calls.terrainContacts=[&](float){
        if(unsupported)return;
        const V3 position=node.worldPosition();
        TerrainBroadPhaseGeometry box{bounds.minimum,bounds.maximum,basis.columns[2]};
        const auto gate=soldierTerrainPointGate(response->collisionGroups(),true,geometry->points.points().size(),position,box,
            [&](float x,float z){return terrain.facetedCollisionSurfaceAt(x,z).height;});
        wroteIntersection=gate==TerrainPointGate::CheckVertices||gate==TerrainPointGate::AboveBroadPhase;
        if(gate==TerrainPointGate::CheckVertices)visitSoldierTerrainContacts(terrain,geometry->points,basis,position,tangent,[&](const auto& c){
            if(c.invokesCollisionCallback&&c.terrainMaterial!=99){
                rememberContact(c.terrainMaterial,c.normal.y);
                frame.support.collision(frame.response,c.normal,true,c.terrainMaterial);
            }
            frame.response.accumulate(c.relativePoint,c.velocity,c.normal,material(c.bodyMaterial),material(c.terrainMaterial),c.penetration);
            intersection.add(c.worldPoint);
        });
        if(wroteIntersection){
            frame.underWater=soldierImmersion(geometry->points,basis,position,terrain.waterLevelAt(position));
            if(frame.underWater>0){
                frame.support.collision(frame.response,{0,1,0},true,1);
                rememberContact(1,1);
            }
        }
    };
    collideRootSoldierFrame(frame,parameters,stamp,calls);
    if(unsupported){node.setRootAbsoluteTransformation(previous);world_->drainGrid();return false;}
    publish();
    if(soundContact)held->stageSoldierSoundContact(soundContact->first,soundContact->second);
    physical->rotationalSpeed=physical->rotationalAcceleration={};
    response->collisionChecked=frame.checkedStamp;
    if(wroteIntersection)response->intersectsTerrain=intersection.count!=0;
    return true;
}
}
