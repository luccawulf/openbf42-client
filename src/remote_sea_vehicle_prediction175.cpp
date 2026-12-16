// SPDX-License-Identifier: GPL-3.0-or-later
#include "remote_sea_vehicle_prediction175.hpp"
#include "remote_sea_vehicle_parts178.hpp"
#include "object_response_dynamic140.hpp"
#include "terrain.hpp"
#include <algorithm>
#include <deque>

namespace bf {
namespace {
struct MarineNodeState {
    int sleep;
    float immersion;
};
struct MarineRotationState {
    ObjectNode* node;
    M4 relative;
    ObjectRotationalConstruction149 rotation;
};
struct MarineContactState {
    SoldierResponse contacts;
    V3 secondary;
    float angle;
    bool intersectsTerrain;
};
struct MarineFrame {
    uint32_t sequence;
    M4 pose;
    VehicleRootPhysics body;
    std::vector<MarineNodeState> nodes;
    std::vector<MarineContactState> contacts;
    std::vector<CarEngine> engines;
    std::vector<RemoteMarineState> marine;
    std::vector<MarineRotationState> rotations;
};
}

struct RemoteSeaVehiclePrediction175::Impl {
    ObjectNode* root=nullptr;
    std::optional<uint32_t> pending;
    std::deque<MarineFrame> history;
    std::vector<ObjectNode*> physicsOrder,normalOrder,contactOrder,rotationOrder;
    // Revalidate the active LOD branches each tick while retaining the vector
    // storage for long ships with dozens of collision and control children.
    std::vector<ObjectNode*> nextPhysics,nextNormal,nextContacts,nextRotations;
    bool prepare(RemoteActorWorld143& actors,ObjectNode& hull){
        auto* controller=actors.owner(hull);
        if(!controller||hull.parent||!controller->pco()||!controller->definition()->pco||
            controller->definition()->pco->vehicleCategory!=1||!controller->dynamicPhysics()||
            !controller->dynamicPhysics()->separateUpdate||controller->destroyedByDamage())return false;
        nextPhysics.clear();nextNormal.clear();nextContacts.clear();nextRotations.clear();
        bool eligible=true,propeller=false,floating=false;
        auto visit=[&](const auto& self,ObjectNode& node,bool mobilePath)->void{
            auto* part=actors.owner(node);if(!part||(node.flags&1))return;
            const bool mobile=mobilePath&&part->dynamicPhysics();
            // performHandleUpdate traverses active children even below a fixed bundle.
            // Retain their angle integrators, except the station camera. Its
            // local look and pivot are sampled outside chassis replay.
            if(part->rotational()&&!part->camera())nextRotations.push_back(&node);
            if((node.flags&0x1000)&&(part->wing()||part->floater()||part->engine()))nextNormal.push_back(&node);
            if((node.flags&0x200)&&part->dynamicResponse()&&part->dynamicPhysics())nextContacts.push_back(&node);
            for(auto* child=actors.child(node);child;child=child->sibling)
                if(child->templateClass!=0xc4c2&&child->templateClass!=0x9493)self(self,*child,mobile);
            if(!mobile)return;
            nextPhysics.push_back(&node);
            if(auto* motor=part->engine()){
                if(auto* engine=std::get_if<ShipVehicleEngine>(&motor->drive);engine&&!engine->autonomous)propeller=true;
                else eligible=false;
            }
            if(part->spring())eligible=false;
            if(part->floater()){
                floating=true;auto* parent=node.parent?actors.owner(*node.parent):nullptr;
                if(!parent||!parent->dynamicPhysics())eligible=false;
            }
        };
        visit(visit,hull,true);
        if(!eligible||!propeller||!floating)return false;
        if(root!=&hull||physicsOrder!=nextPhysics||normalOrder!=nextNormal||contactOrder!=nextContacts||rotationOrder!=nextRotations){
            history.clear();pending.reset();root=&hull;
            physicsOrder.swap(nextPhysics);normalOrder.swap(nextNormal);contactOrder.swap(nextContacts);rotationOrder.swap(nextRotations);
        }
        return true;
    }
    MarineFrame capture(RemoteActorWorld143& actors,uint32_t sequence)const{
        MarineFrame f{sequence,root->worldTransform(),readRemoteVehicleBody175(*root,*actors.owner(*root)->dynamicPhysics()),{},{},{},{},{}};
        f.nodes.reserve(physicsOrder.size());f.contacts.reserve(contactOrder.size());
        for(auto* node:physicsOrder){
            auto& part=*actors.owner(*node);auto& physics=*part.dynamicPhysics();
            f.nodes.push_back({physics.sleepiness,physics.underwater});
            if(auto* motor=part.engine())f.engines.push_back(motor->state());
            if(part.wing()||part.floater())f.marine.push_back(captureRemoteMarineState(part));
        }
        f.rotations.reserve(rotationOrder.size());
        for(auto* node:rotationOrder){
            f.rotations.push_back({node,node->relativeTransform(),*actors.owner(*node)->rotational()});
        }
        for(auto* node:contactOrder){
            auto& r=*actors.owner(*node)->dynamicResponse();
            f.contacts.push_back({r.contacts,r.positionalAdjusts,r.wheelAngle,r.intersectsTerrain});
        }
        return f;
    }
};

RemoteSeaVehiclePrediction175::RemoteSeaVehiclePrediction175():impl_(std::make_unique<Impl>()){}
RemoteSeaVehiclePrediction175::~RemoteSeaVehiclePrediction175()=default;
void RemoteSeaVehiclePrediction175::clear(){*impl_=Impl{};}
ObjectNode* RemoteSeaVehiclePrediction175::pendingRoot()const{return impl_->pending?impl_->root:nullptr;}
ObjectNode* RemoteSeaVehiclePrediction175::retainedRoot()const{return impl_->history.empty()?nullptr:impl_->root;}
void RemoteSeaVehiclePrediction175::beforeInput(RemoteActorWorld143& actors,ObjectNode& root,uint32_t sequence){
    auto& s=*impl_;
    if(&root==s.root&&!s.history.empty())return;
    if(s.prepare(actors,root))s.history.push_back(s.capture(actors,sequence-1));
}

bool RemoteSeaVehiclePrediction175::restore(RemoteActorWorld143& actors,ObjectNode& root,uint32_t confirmed){
    auto& s=*impl_;
    if(&root!=s.root)return false;
    if(!s.prepare(actors,root)){clear();return false;}
    auto it=std::find_if(s.history.begin(),s.history.end(),[&](const auto& f){return f.sequence==confirmed;});
    if(it==s.history.end()){clear();return false;}
    root.setRootAbsoluteTransformation(it->pose);
    storeRemoteVehicleBody175(*actors.owner(root)->dynamicPhysics(),it->body);
    size_t body=0,motor=0,marine=0,contact=0;
    for(auto* node:s.physicsOrder){
        auto& part=*actors.owner(*node);auto& physics=*part.dynamicPhysics();const auto& sample=it->nodes[body++];
        physics.sleepiness=sample.sleep;physics.underwater=sample.immersion;
        if(auto* e=part.engine())e->state()=it->engines[motor++];
        if(part.wing()||part.floater())restoreRemoteMarineState(part,it->marine[marine++]);
    }
    for(const auto& state:it->rotations){
        *actors.owner(*state.node)->rotational()=state.rotation;
        originalSetObjectRelativeTransformation(*state.node,state.relative);
    }
    for(auto* node:s.contactOrder){
        auto& r=*actors.owner(*node)->dynamicResponse();const auto& state=it->contacts[contact++];
        r.contacts=state.contacts;r.positionalAdjusts=state.secondary;r.wheelAngle=state.angle;r.intersectsTerrain=state.intersectsTerrain;
    }
    s.history.erase(s.history.begin(),it);
    s.history.erase(std::next(s.history.begin()),s.history.end());s.pending.reset();return true;
}

void RemoteSeaVehiclePrediction175::retainConfirmation(RemoteActorWorld143& actors,ObjectNode& root,uint32_t confirmed){
    auto& s=*impl_;
    if(s.root==&root&&!s.history.empty()&&s.history.front().sequence==confirmed)
        s.history.front()=s.capture(actors,confirmed);
}
bool RemoteSeaVehiclePrediction175::advance(RemoteActorWorld143& actors,ObjectNode& root,const Terrain& terrain,
        const AiPlayerInput& input,float dt,uint32_t sequence,bool deferCollision){
    auto& s=*impl_;
    if(!actors.framesBeforeSleep_||!s.prepare(actors,root)){clear();return false;}
    if(s.pending==sequence||(!s.history.empty()&&s.history.back().sequence==sequence))return true;
    if(s.history.empty())s.history.push_back(s.capture(actors,sequence-1));
    const auto controls=VehicleTurretInput::sample(input);
    for(auto* node:actors.owner(root)->pco()->inputObjects)
        if(auto* part=actors.owner(*node))sampleRemoteMarinePart(*part,input,controls);
    for(auto* node:s.normalOrder)updateRemoteMarinePart(*node,*actors.owner(*node),dt);
    auto& physics=*actors.owner(root)->dynamicPhysics();auto body=readRemoteVehicleBody175(root,physics);
    const auto frames=actors.framesBeforeSleep_();
    for(auto* node:s.physicsOrder){
        if(node==&root)integrateRemoteVehicleBody175(root,physics,body,actors.traversal_,dt,frames,actors.physicsWind());
        else{
            auto& part=*actors.owner(*node);
            if(!applyRemoteMarinePart(actors,root,*node,part,body,actors.traversal_,terrain.waterLevel,frames,actors.physicsWind()))
                part.dynamicPhysics()->sleepiness=body.sleepiness;
        }
    }
    s.pending=sequence;
    return deferCollision||finish(actors,terrain,true);
}
bool RemoteSeaVehiclePrediction175::finish(RemoteActorWorld143& actors,const Terrain& terrain,bool replay){
    auto& s=*impl_;if(!s.pending)return true;
    const auto sequence=*s.pending;s.pending.reset();
    if(!actors.solveControlledVehicleContacts(*s.root,s.contactOrder,terrain,replay)){
        restore(actors,*s.root,s.history.back().sequence);
        actors.world_->drainGrid();
        clear();
        return false;
    }
    s.history.push_back(s.capture(actors,sequence));
    return true;
}
}
