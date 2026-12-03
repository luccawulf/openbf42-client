// SPDX-License-Identifier: GPL-3.0-or-later
#include "remote_actor_world143.hpp"
#include "remote_vehicle_body175.hpp"
#include "object_engine149.hpp"
#include "object_initialization.hpp"
#include "object_schedule.hpp"
#include "object_selection.hpp"
#include "object_response_dynamic140.hpp"
#include "object_spring151.hpp"
#include "player.hpp"
#include "soldier_terrain.hpp"
#include "terrain.hpp"
#include "vehicle_physics.hpp"

namespace bf {
namespace {
bool enabledBranch(const ObjectNode& node){
    for(auto* p=&node;p;p=p->parent)if(p->flags&1)return false;
    return true;
}
}

void RemoteActorWorld143::updateVehicleSprings(float step,ObjectNode* separatelySimulated){
    visit([&](ObjectNode& node,const ObjectSimpleOwner136& part){
        if(part.spring()&&(!separatelySimulated||&node.root()!=separatelySimulated)&&enabledBranch(node))
            updateVehicleSpring(node,part,step,nullptr);
    });
}

void RemoteActorWorld143::updateVehicleSpring(ObjectNode& node,const ObjectSimpleOwner136& part,float step,VehicleRootPhysics* body){
    // PhysicsSpring::updatePhysics (4df74) samples its previous compression,
    // then an awake root restores the relative resting translation and identity.
    auto* spring=part.spring();
    if(!spring||!node.parent)return;
    if(auto* response=part.dynamicResponse();response&&(response->permanentGrip()&8))
        response->setPermanentGrip(spring->occupied?10:9);
    auto* child=part.dynamicPhysics();auto* root=owner(node.root());
    auto* chassis=root?root->dynamicPhysics():nullptr;
    if(!child||!chassis)return;
    const auto contribution=spring->suspension.update(node.parent->worldTransform(),node.root().worldPosition(),node.worldPosition(),Player::gravity,step);
    child->sleepiness=body?body->sleepiness:chassis->sleepiness;
    if(child->sleepiness<=0)return;
    auto rest=matrix_identity_float4x4;rest.columns[3].xyz=spring->suspension.rest;
    originalSetObjectRelativeTransformation(node,rest);
    if(body)body->angular.addAcceleration(body->linear,contribution.arm,contribution.acceleration);

}

void RemoteActorWorld143::solveVehicleWheels(const Terrain* terrain,ObjectNode* separatelySimulated,bool driverContactTick){
    CandidateScratch scratch;
    CandidateReuse candidates{scratch,true};
    ObjectNode* candidateRoot=nullptr;
    const auto* driver=driverContactTick&&separatelySimulated?owner(*separatelySimulated):nullptr;
    // The awake driver already gathers two-sided mesh checks in its own
    // normal and replay passes. A sleeping chassis skips that gather.
    auto* sleepingDriver=driver&&driver->dynamicPhysics()&&driver->dynamicPhysics()->sleepiness<=0?
        separatelySimulated:nullptr;
    if(world_&&responses_){world_->drainGrid();responses_->resetCollisionCheck();}
    visit([&](ObjectNode& node,const ObjectSimpleOwner136& part){
        const bool peer=sleepingDriver&&!node.parent&&part.definition()->pco&&!part.soldier();
        if(!peer&&!part.spring())return;
        auto& root=node.root();
        if(&root==separatelySimulated||!enabledBranch(node)||(root.flags&0x201)!=0x200)return;
        if(peer)gatherSleepingDriverContacts(root,part,*sleepingDriver);
        if(!part.spring())return;
        auto* physics=part.dynamicPhysics();
        if(!physics||physics->separateUpdate)return;
        auto* chassis=owner(root)->dynamicPhysics();
        if(!chassis)return;
        if(world_&&responses_&&candidateRoot!=&root){
            candidateRoot=&root;candidates.reset();
            if(owner(root)->dynamicResponse()&&!chassis->separateUpdate&&chassis->sleepiness>0)
                candidates.prepare(&root,false,[&](GridResults& list){
                    const auto request=collisionCandidateRequest(root.worldPosition(),root.boundingRadius(traversal_),
                        chassis->linear.velocity,1.f/simulationFps_,false);
                    queryCollisionSphereGrid(world_->collisionBinary().root(),world_->collisionQuad(),*request,list);
                });
        }
        std::optional<int> material;
        solveGroundVehicleContact(node,part,terrain,nullptr,candidateRoot?&candidates:nullptr,&material);
        if(material)part.spring()->contacts.collision(*material);
    });
}

void RemoteActorWorld143::gatherSleepingDriverContacts(ObjectNode& peer,const ObjectSimpleOwner136& part,ObjectNode& driver){
    auto* chassis=part.dynamicPhysics();
    if(!chassis||chassis->separateUpdate||!world_||!responses_)return;
    // The ordinary manager walks the collision LOD's response chain (0x3ec60).
    // Only the driven chassis and its separately updated children take impulses.
    CandidateScratch scratch;
    CandidateReuse candidates{scratch,true};
    const auto body=readRemoteVehicleBody175(peer,*chassis);
    const auto material=[this](uint32_t id){return vehicleContactMaterial(id);};
    for(auto* link=peer.response;link;link=link->getNext(traversal_)){
        auto* source=link->owner;
        auto* sourceOwner=source?owner(*source):nullptr;
        auto* physics=sourceOwner?sourceOwner->dynamicPhysics():nullptr;
        auto* response=sourceOwner?sourceOwner->dynamicResponse():nullptr;
        if(!physics||!response||physics->separateUpdate||physics->sleepiness<=0||(source->flags&0x201)!=0x200)continue;
        VehicleResponse observer(response->permanentGrip());
        gatherGroundScenery(*source,*sourceOwner,observer,body,material,&candidates,nullptr,true,&driver);
        // Root and subsequent children share this grid result. If it excludes
        // the driver, none of this chain can reach the local response.
        if(scratch.objects.empty())break;
    }
}

ContactMaterial RemoteActorWorld143::vehicleContactMaterial(uint32_t id)const{
    const auto& materials=runtime_.materials();
    auto* value=materials.getMaterialPtr(id);
    if(!value)value=materials.getMaterialPtr(0);
    return value?ContactMaterial{value->friction,value->elasticity,value->resistance}:ContactMaterial{1,1,1};
}

bool RemoteActorWorld143::solveGroundVehicleContact(ObjectNode& node,const ObjectSimpleOwner136& part,const Terrain* terrain,VehicleRootPhysics* body,CandidateReuse* candidates,std::optional<int>* springMaterial){
    const auto material=[this](uint32_t id){return vehicleContactMaterial(id);};
    if((node.flags&0x201)!=0x200)return true;
    auto* response=part.dynamicResponse();auto* physics=part.dynamicPhysics();
    if(!response||!physics)return true;
    const bool awake=physics->sleepiness>0;
    if(body)response->collisionChecked=responses_->collisionCheckedCounter()-1;
    const auto bounds=remoteVehiclePhysicsBounds175(node,traversal_);
    auto& root=node.root();auto* rootOwner=owner(root);
    auto* chassis=rootOwner?rootOwner->dynamicPhysics():nullptr;
    if(!chassis)return true;

    CarEngine* engine=nullptr;
    for(auto* ancestor=node.parent;ancestor&&!engine;ancestor=ancestor->parent){
        auto* source=owner(*ancestor);if(source&&source->engine())engine=&source->engine()->state();
    }
    const uint8_t grip=response->permanentGrip();
    if((grip&4)&&!engine)return true;
    VehicleResponse wheel(grip);
    wheel.spin=response->wheelAngle;wheel.contacts=response->contacts;wheel.secondaryCorrection=response->positionalAdjusts;
    if(awake&&body){
        if(!gatherGroundScenery(node,part,wheel,*body,material,candidates,springMaterial))return false;
    }else if(awake&&candidates){
        const auto observed=readRemoteVehicleBody175(root,*chassis);
        gatherGroundScenery(node,part,wheel,observed,material,candidates,springMaterial,true);
    }
    if(awake&&terrain&&!(response->collisionGroups()&1)){
        auto* source=response->cache.getVertices(0,traversal_);
        const auto* vertices=source&&source->selectedVertices?source->selectedVertices():nullptr;
        if(vertices&&!vertices->empty()){
            const auto world=node.worldTransform();
            std::optional<TerrainBroadPhaseGeometry> broad;
            if(bounds)broad=TerrainBroadPhaseGeometry{bounds->minimum,bounds->maximum,world.columns[2].xyz};
            const auto gate=soldierTerrainPointGate(0,true,unsigned(vertices->size()),node.worldPosition(),broad,
                [&](float x,float z){return terrain->facetedCollisionSurfaceAt(x,z).height;});
            TerrainIntersectionMean hits;
            const auto tangent=[&](V3 p){return rootTangentSpeed(p,root.worldPosition(),chassis->linear.velocity,chassis->rotationalSpeed);};
            const simd::float3x3 rotation{world.columns[0].xyz,world.columns[1].xyz,world.columns[2].xyz};
            const auto result=visitVehicleTerrainAndWater(*terrain,*vertices,rotation,node.worldPosition(),gate,tangent,[&](const SoldierTerrainContact& c){
                if(springMaterial&&c.invokesCollisionCallback)*springMaterial=int(c.terrainMaterial);
                wheel.accumulate(c.relativePoint,c.velocity,c.normal,material(c.bodyMaterial),material(c.terrainMaterial),c.penetration);
                if(&node!=&root)if(auto* primary=rootOwner->dynamicResponse())wheel.secondaryCorrection=primary->contacts.penetrationCorrection;
                hits.add(c.worldPoint);
            });
            physics->underwater=result.immersion;
            response->intersectsTerrain=hits.count!=0;
        }
    }
    if(terrain){
        if(part.spring()){
            const auto adjust=wheel.springCorrection();
            if(simd_any(adjust!=V3{0,0,0}))node.setPhysicsPosition(node.worldPosition()+adjust);
        }else if(body){
            const auto impulse=wheel.bodyImpulse(simulationFps_);
            if(simd_any(impulse.positionDelta!=V3{})){
                root.setPhysicsPosition(root.worldPosition()+impulse.positionDelta);
                body->linear.position=root.worldPosition();
                body->angular.addAcceleration(body->linear,node.worldPosition()+wheel.contacts.meanPoint-root.worldPosition(),impulse.acceleration);
            }
        }
    }
    // An observing client consumes replicated engine feedback. The controlled
    // engine uses the friction feedback on its next locally simulated tick.
    auto observerCopy=engine&&!chassis->separateUpdate?std::optional<CarEngine>(*engine):std::nullopt;
    auto* drive=observerCopy?&*observerCopy:engine;
    const auto position=node.relativeTransform().columns[3].xyz;
    const auto rpm=drive?std::optional<float>(drive->differentialRPM(position.x)):std::nullopt;
    VehicleResponse::Calls calls;
    calls.nodeSleeping=!awake;
    calls.spin=[&](float angle){originalSetObjectRelativeTransformation(node,placementTransform(position,V3{0,angle,0}));};
    if(body){
        calls.resistance=[&](V3 value){body->angular.addAcceleration(body->linear,V3{},value);};
        calls.friction=[&](V3 value){body->linear.position=root.worldPosition();body->linear.addFriction(node.worldPosition()+wheel.contacts.meanPoint,value);};
        calls.wake=[&]{body->sleepiness=framesBeforeSleep_();};
    }
    const auto& basis=node.parent?node.parent->worldTransform():node.worldTransform();
    wheel.friction(Player::gravity,simulationFps_,chassis->sleepiness,basis.columns[2].xyz,basis.columns[0].xyz,
        part.spring()&&bounds?&*bounds:nullptr,drive,calls,rpm);
    response->wheelAngle=wheel.spin;response->contacts=wheel.contacts;response->positionalAdjusts=wheel.secondaryCorrection;

    return true;
}
}
