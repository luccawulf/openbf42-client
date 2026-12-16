// SPDX-License-Identifier: GPL-3.0-or-later
#include "remote_aircraft_prediction175.hpp"
#include "remote_actor_world143.hpp"
#include "remote_vehicle_body175.hpp"
#include "remote_sea_vehicle_parts178.hpp"
#include "collision_transform.hpp"
#include "object_engine149.hpp"
#include "object_landing_gear153.hpp"
#include "object_initialization.hpp"
#include "object_rotational149.hpp"
#include "object_response_dynamic140.hpp"
#include "object_selection.hpp"
#include "object_spring151.hpp"
#include "player.hpp"
#include "terrain.hpp"
#include <algorithm>
#include <cmath>
#include <deque>
namespace bf {
namespace {
struct MotorSample {ObjectNode* node;CarEngine state;};
struct SpringSample {
    ObjectNode* node;
    VehicleSpring suspension;
    float wheelSpeed;
    M4 relative;
    std::optional<V3> unloadedPosition;
    bool active;

    // Local-only wheels have no SpringNetworkable update. Keep the support
    // plane from this input when the server corrects the airframe. Otherwise
    // the old compression becomes a fictitious velocity on the next tick.
    void reconcile()const{
        if(!unloadedPosition)return;
        const auto& parent=node->parent->worldTransform();
        const auto delta=originalTransformPoint(parent,suspension.rest)-*unloadedPosition;
        if(simd_equal(delta,V3{}))return;
        const V3 compression=relative.columns[3].xyz-suspension.rest;
        const float travel=simd_length(compression);
        const V3 axis=compression/travel;
        const float movement=simd_dot(delta,originalTransformDirection(parent,axis));
        // The same displacement limits as VehicleResponse::springCorrection.
        // Only the normal component changes. Preserve wheel spin, tangential
        // movement and the preceding tick's damping sample.
        auto adjusted=relative;
        adjusted.columns[3].xyz=suspension.rest+axis*std::clamp(travel-movement,0.f,1.f);
        originalSetObjectRelativeTransformation(*node,adjusted);
    }
};
struct ResponseSample {
    ObjectNode* node;
    SoldierResponse accumulators;
    V3 adjustments;
    float angle;
    bool intersects;
};
struct MobileSample {ObjectNode* node;float underwater;int sleep;};
struct GearSample {ObjectNode* node;ObjectLandingGear153 state;};
struct SurfaceSample {ObjectNode* node;RemoteMarineState state;};
struct RotatingSample {ObjectNode* node;ObjectRotationalConstruction149 state;M4 relative;};
struct FlightSample {
    uint32_t sequence;
    M4 transform;
    PositionalPhysics linear;
    V3 spin,torque;
    int sleep;
    std::vector<MotorSample> motors;
    std::vector<SurfaceSample> surfaces;
    std::vector<SpringSample> springs;
    std::vector<RotatingSample> rotations;
    std::vector<MobileSample> mobile;
    std::vector<ResponseSample> responses;
    std::vector<GearSample> gears;
    bool supported()const{
        for(const auto& r:responses)if(r.intersects||r.accumulators.count)return true;
        for(const auto& m:mobile)if(m.underwater>0)return true;
        for(const auto& s:springs)
            if(s.active&&!simd_equal(s.relative.columns[3].xyz,s.suspension.rest))return true;
        return false;
    }
};
// Display only. Keep the replayed physical body and the numbered input
// history untouched. A fresh packet may undo an earlier timing shift.
struct FlightPresentation {
    struct Anchor {uint32_t frame,sequence;};
    struct Shift {V3 distance;float remaining,total;};
    std::optional<Anchor> anchor;
    std::deque<Shift> shifts;
    V3 offset{};
    void clear(){anchor.reset();shifts.clear();offset={};}
    void tick(){
        offset={};
        for(auto& s:shifts){
            s.remaining-=1;
            if(s.remaining>0)offset+=s.distance*(s.remaining/s.total);
        }
        while(!shifts.empty()&&shifts.front().remaining<=0)shifts.pop_front();
    }
};
}
struct RemoteAircraftPrediction175::Impl {
    FlightPresentation display;
    V3 beforeReplay{},predictedAck{};
    ObjectNode* controlled=nullptr;
    std::deque<FlightSample> history;
    std::optional<uint32_t> deferred;
    std::vector<ObjectNode*> parts;
    std::vector<ObjectNode*> collisionOrder;
    static bool retains(const ObjectNode& node,const ObjectSimpleOwner136& part){
        return part.dynamicPhysics()||part.dynamicResponse()||part.floater()||part.landingGear()||part.wing()||part.spring()||part.engine()||node.templateClass==0x947d;
    }
    static std::vector<ObjectNode*> stateParts(RemoteActorWorld143& actors,ObjectNode& root){
        std::vector<ObjectNode*> result;
        const auto collect=[&](const auto& self,ObjectNode& node)->void{
            if(node.flags&1)return;
            for(auto* child=actors.child(node);child;child=child->sibling)
                if(child->templateClass!=0xc4c2&&child->templateClass!=0x9493)self(self,*child);
            if(const auto* part=actors.owner(node);part&&retains(node,*part))result.push_back(&node);
        };
        collect(collect,root);return result;
    }
    FlightSample capture(RemoteActorWorld143& actors,ObjectNode& root,uint32_t sequence){
        auto* body=actors.owner(root)->dynamicPhysics();
        FlightSample state{sequence,root.worldTransform(),body->linear,body->rotationalSpeed,body->rotationalAcceleration,body->sleepiness,{},{},{},{},{},{},{}};
        for(auto* node:parts){
            auto* part=actors.owner(*node);
            if(auto* ph=part->dynamicPhysics())state.mobile.push_back({node,ph->underwater,ph->sleepiness});
            if(auto* r=part->dynamicResponse())state.responses.push_back({node,r->contacts,r->positionalAdjusts,r->wheelAngle,r->intersectsTerrain});
            if(auto* gear=part->landingGear())state.gears.push_back({node,*gear});
            if(part->wing()||part->floater())state.surfaces.push_back({node,captureRemoteMarineState(*part)});
            if(auto* spring=part->spring())
                state.springs.push_back({node,spring->suspension,spring->wheelSpeed,node->relativeTransform(),{},(node->flags&0x201)==0x200});
            else if(auto* motor=part->engine())
                state.motors.push_back({node,motor->state()});
            else if(node->templateClass==0x947d||part->landingGear()||part->wing()||part->floater())
                state.rotations.push_back({node,*part->rotational(),node->relativeTransform()});
        }
        return state;
    }
};
RemoteAircraftPrediction175::RemoteAircraftPrediction175():impl_(std::make_unique<Impl>()){}
RemoteAircraftPrediction175::~RemoteAircraftPrediction175()=default;
void RemoteAircraftPrediction175::clear(){impl_->controlled=nullptr;impl_->parts.clear();impl_->collisionOrder.clear();impl_->history.clear();impl_->deferred.reset();resetPresentation();}
void RemoteAircraftPrediction175::resetPresentation(){impl_->display.clear();}
V3 RemoteAircraftPrediction175::displayOffset()const{return impl_->display.offset;}
void RemoteAircraftPrediction175::finishCorrection(uint32_t frame,uint32_t pending,float fps,uint32_t interpolationMs){
    auto& s=*impl_;auto& display=s.display;
    const float window=float(interpolationMs)*fps/1000.f;
    if(!(window>1)||s.history.empty()||s.history.size()-1!=pending){display.clear();return;}
    const auto& ack=s.history.front();
    const auto& last=s.history.back();
    if(last.sequence-ack.sequence!=pending||ack.supported()||last.supported()){display.clear();return;}
    const auto prior=display.anchor;
    display.anchor=FlightPresentation::Anchor{frame,ack.sequence};
    if(!prior)return;
    const auto frames=frame-prior->frame,inputs=ack.sequence-prior->sequence;
    if(frames==0&&inputs==0)return;
    if(frames>window||inputs>window){display.clear();return;}
    const float skew=float(frames)-float(inputs);
    if(skew==0)return;

    // Require independent agreement between the clock difference and
    // the measured displacement at the acknowledged input, to the nearest
    // simulation tick. A warp or transverse physics correction is not time.
    const V3 travel=ack.linear.velocity/fps;
    const V3 error=ack.transform.columns[3].xyz-s.predictedAck;
    if(!(simd_length_squared(error-skew*travel)<.25f*simd_length_squared(travel)))return;
    for(const auto& sample:s.history)if(sample.supported()){display.clear();return;}
    const V3 step=last.linear.velocity/fps;
    const float length2=simd_length_squared(step);
    if(!(length2>0)||!std::isfinite(length2))return;
    // Only return the component along the replayed flight path, never
    // steering, and never more than the server/input clock difference.
    const V3 shift=last.transform.columns[3].xyz-s.beforeReplay;
    const float ticks=std::clamp(simd_dot(shift,step)/length2,std::min(0.f,skew),std::max(0.f,skew));
    if(ticks==0||!std::isfinite(ticks))return;
    const V3 distance=-ticks*step;
    if(!display.shifts.empty()&&display.shifts.back().remaining==window)
        display.shifts.back().distance+=distance;
    else display.shifts.push_back({distance,window,window});
    display.offset+=distance;
}
void RemoteAircraftPrediction175::beforeInput(RemoteActorWorld143& actors,ObjectNode& root,uint32_t sequence){
    auto& s=*impl_;
    if(s.controlled==&root&&!s.history.empty())return;
    const auto* part=actors.owner(root);
    if(root.parent||!part||!part->pco()||!part->definition()->pco||part->definition()->pco->vehicleCategory!=2||
        !part->dynamicPhysics()||!part->dynamicPhysics()->separateUpdate||part->destroyedByDamage())return;
    clear();s.controlled=&root;s.parts=Impl::stateParts(actors,root);
    s.history.push_back(s.capture(actors,root,sequence-1));
}
ObjectNode* RemoteAircraftPrediction175::retainedRoot()const{return impl_->controlled;}
std::vector<RemoteFlightPose175> RemoteAircraftPrediction175::exitPath(const ObjectNode& root,uint32_t frame)const{
    std::vector<RemoteFlightPose175> result;
    const auto& s=*impl_;
    if(s.controlled!=&root||s.deferred||s.history.empty())return result;
    const auto last=s.history.back().sequence;
    for(const auto& sample:s.history){
        if(sample.supported())return {};
        result.push_back({s.controlled,frame-(last-sample.sequence),sample.transform,sample.linear.velocity,sample.spin});
    }
    return result;
}
ObjectNode* RemoteAircraftPrediction175::pendingRoot()const{return impl_->deferred?impl_->controlled:nullptr;}
bool RemoteAircraftPrediction175::finishDeferredContacts(RemoteActorWorld143& actors,const Terrain& terrain,bool replay){
    auto& s=*impl_;if(!s.deferred)return true;
    const auto sequence=*s.deferred;s.deferred.reset();
    if(!s.history.empty()&&s.history.back().sequence==sequence)return true;
    auto& root=*s.controlled;
    if(!actors.solveControlledVehicleContacts(root,s.collisionOrder,terrain,replay)){
        restore(actors,root,s.history.back().sequence);
        actors.world_->drainGrid();
        clear();
        return false;
    }
    s.history.push_back(s.capture(actors,root,sequence));
    if(!replay&&!s.display.shifts.empty()){
        if(s.history.back().supported())s.display.clear();
        else s.display.tick();
    }
    return true;
}
bool RemoteAircraftPrediction175::restore(RemoteActorWorld143& actors,ObjectNode& root,uint32_t confirmed){
    auto& s=*impl_;
    if(&root!=s.controlled||s.history.empty())return false;
    if(s.parts!=Impl::stateParts(actors,root)){clear();return false;}
    auto it=std::find_if(s.history.begin(),s.history.end(),[&](const auto& frame){return frame.sequence==confirmed;});
    if(it==s.history.end()){clear();return false;}
    s.beforeReplay=root.worldPosition();
    s.predictedAck=it->transform.columns[3].xyz;
    s.deferred.reset();
    auto& body=*actors.owner(root)->dynamicPhysics();
    root.setRootAbsoluteTransformation(it->transform);
    body.linear=it->linear;body.rotationalSpeed=it->spin;body.rotationalAcceleration=it->torque;body.sleepiness=it->sleep;
    for(const auto& sample:it->mobile){
        auto* ph=actors.owner(*sample.node)->dynamicPhysics();ph->underwater=sample.underwater;ph->sleepiness=sample.sleep;
    }
    for(const auto& sample:it->responses){
        auto* r=actors.owner(*sample.node)->dynamicResponse();
        r->contacts=sample.accumulators;r->positionalAdjusts=sample.adjustments;r->wheelAngle=sample.angle;r->intersectsTerrain=sample.intersects;
    }
    for(const auto& sample:it->gears)*actors.owner(*sample.node)->landingGear()=sample.state;
    for(const auto& m:it->motors)actors.owner(*m.node)->engine()->state()=m.state;
    for(const auto& rotation:it->rotations){
        *actors.owner(*rotation.node)->rotational()=rotation.state;
        originalSetObjectRelativeTransformation(*rotation.node,rotation.relative);
    }
    for(auto& spring:it->springs){
        auto* part=actors.owner(*spring.node)->spring();part->suspension=spring.suspension;part->wheelSpeed=spring.wheelSpeed;
        originalSetObjectRelativeTransformation(*spring.node,spring.relative);
        const auto& wheel=*spring.node;
        if(wheel.parent&&(wheel.flags&0x201)==0x200&&it->sleep>0&&
           simd_length_squared(spring.relative.columns[3].xyz-spring.suspension.rest)>0&&
           !actors.vehiclePart(*spring.node))
            spring.unloadedPosition=originalTransformPoint(wheel.parent->worldTransform(),spring.suspension.rest);
    }
    for(const auto& sample:it->surfaces)restoreRemoteMarineState(*actors.owner(*sample.node),sample.state);
    s.history.erase(s.history.begin(),it);s.history.erase(std::next(s.history.begin()),s.history.end());return true;
}
void RemoteAircraftPrediction175::retainConfirmation(RemoteActorWorld143& actors,ObjectNode& root,uint32_t confirmed){
    auto& s=*impl_;
    if(s.controlled==&root&&!s.history.empty()&&s.history.front().sequence==confirmed){
        for(const auto& spring:s.history.front().springs)spring.reconcile();
        s.history.front()=s.capture(actors,root,confirmed);
    }
}
bool RemoteAircraftPrediction175::advance(RemoteActorWorld143& actors,ObjectNode& root,const Terrain& terrain,
        const AiPlayerInput& input,float dt,uint32_t sequence,bool normalFrame){
    auto& s=*impl_;
    auto* controller=actors.owner(root);
    if(!controller||root.parent||!controller->pco()||!controller->definition()->pco||controller->definition()->pco->vehicleCategory!=2||
        !controller->dynamicPhysics()||controller->destroyedByDamage()||!actors.framesBeforeSleep_){clear();return false;}
    auto* physics=controller->dynamicPhysics();
    if(!physics->separateUpdate){clear();return false;}
    if(s.controlled!=&root){clear();s.controlled=&root;}
    // performMobilePhysicsUpdate (417f30): descend through mobile nodes only,
    // prune subordinate PCO/soldier controllers, update children before parent.
    std::vector<ObjectNode*> stateParts,ordinary,physicsParts,collisionOrder;
    bool eligible=true,hasAirEngine=false;
    auto visit=[&](const auto& self,ObjectNode& node,bool parentMobile)->void{
        if(node.flags&1)return;
        auto* part=actors.owner(node);
        const bool mobile=parentMobile&&part&&part->dynamicPhysics();
        if(part&&(node.flags&0x200)&&part->dynamicResponse())collisionOrder.push_back(&node);
        if(part&&(node.flags&0x1000)&&(part->wing()||part->engine()||part->landingGear()||part->floater()))ordinary.push_back(&node);
        for(auto* child=actors.child(node);child;child=child->sibling)
            if(child->templateClass!=0xc4c2&&child->templateClass!=0x9493)self(self,*child,mobile);
        if(!part)return;
        if(auto* engine=part->engine();engine&&std::holds_alternative<AircraftEngine>(engine->drive))hasAirEngine|=mobile;
        if(mobile&&part->wing()&&part->wing()->wingLift+part->wing()->flapLift==0)eligible=false;
        if(Impl::retains(node,*part)){
            stateParts.push_back(&node);
            if(mobile && &node!=&root)physicsParts.push_back(&node);
        }
    };
    visit(visit,root,true);
    if(!eligible||!hasAirEngine){clear();return false;}
    if(s.parts!=stateParts){s.history.clear();s.deferred.reset();s.display.clear();s.parts=std::move(stateParts);}
    if(s.history.empty())s.history.push_back(s.capture(actors,root,sequence-1));
    s.collisionOrder=std::move(collisionOrder);
    if(s.deferred==sequence||s.history.back().sequence==sequence)return true;
    const auto start=root.worldPosition();
    auto selected=controller->pco()->selectedCamera();
    auto* selectedOwner=selected?actors.owner(*selected):nullptr;
    auto* camera=selectedOwner?selectedOwner->camera():nullptr;
    const bool toggle=camera&&camera->definition->toggleMouseLook,looking=input.test(11);
    const auto sampled=VehicleTurretInput::sample(input);
    auto body=readRemoteVehicleBody175(root,*physics);
    const auto frames=actors.framesBeforeSleep_();
    for(auto* node:controller->pco()->inputObjects){
        auto* part=actors.owner(*node);if(!part)continue;
        if(part->wing()){
            auto* rot=part->rotational();const auto& d=*part->definition()->rotational;
            const unsigned channel=d.input[1];
            const bool suppressed=toggle&&((looking&&channel<3)||(!looking&&(channel==4||channel==5)));
            const float value=d.maximumSpeed.y!=0&&!suppressed?input.get(channel):0;
            rot->inputs.y=part->criticallyDamaged()?float(.2*double(value)):value;
        }else if(auto* motor=part->engine()){
            if(auto* air=std::get_if<AircraftEngine>(&motor->drive);air&&!air->autonomous){
                air->state.setOccupied(true,part->criticallyDamaged());
                air->state.sampleInput(sampled);
            }else if(auto* ground=std::get_if<CarEngine>(&motor->drive);ground&&!normalFrame){
                ground->sampleInput(sampled);
            }else sampleRemoteMarinePart(*part,input,sampled);
        }else if(part->floater())sampleRemoteMarinePart(*part,input,sampled);
    }
    // performHandleUpdate visits registered objects before their children.
    for(auto* node:ordinary){
        auto* part=actors.owner(*node);
        if(updateRemoteMarinePart(*node,*part,dt))continue;
        if(auto* motor=part->engine()){
            if(std::holds_alternative<AircraftEngine>(motor->drive)||!normalFrame)motor->state().updateControls(dt);
        }else if(part->landingGear()){
            actors.updateLandingGear(*node,*part,dt);
        }
    }
    for(auto* node:physicsParts){
        auto* part=actors.owner(*node);
        if(applyRemoteMarinePart(actors,root,*node,*part,body,actors.traversal_,terrain.waterLevel,frames,actors.physicsWind()))continue;
        if(auto* motor=part->engine()){
            const float rpm=motor->state().rpm;
            if(std::abs(rpm)<.05000000074505806f)part->dynamicPhysics()->sleepiness=body.sleepiness;
            body.engineWake(rpm,frames);
            if(auto* air=std::get_if<AircraftEngine>(&motor->drive)){
                const auto force=air->physics(node->worldTransform(),body.linear.velocity,terrain.waterLevel);
                if(force.apply)body.angular.addAcceleration(body.linear,force.point-start,force.acceleration);
            }
        }else if(part->spring())actors.updateVehicleSpring(*node,*part,dt,&body);
        else part->dynamicPhysics()->sleepiness=body.sleepiness;
    }
    integrateRemoteVehicleBody175(root,*physics,body,actors.traversal_,dt,frames,actors.physicsWind());
    s.deferred=sequence;
    return normalFrame||finishDeferredContacts(actors,terrain,true);
}
}
