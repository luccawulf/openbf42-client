// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "remote_actor_world143.hpp"
#include "remote_aircraft_prediction175.hpp"
#include "remote_ground_vehicle_prediction175.hpp"
#include "remote_sea_vehicle_prediction175.hpp"
#include "remote_station_prediction182.hpp"
namespace bf {
class RemoteVehiclePrediction175 {
    RemoteAircraftPrediction175 air_;
    RemoteGroundVehiclePrediction175 ground_;
    RemoteSeaVehiclePrediction175 sea_;
public:
    RemoteStationPrediction182 stationAngles;
    RemoteAircraftPrediction175& flight(){return air_;}
    const RemoteAircraftPrediction175& flight()const{return air_;}
    simd::float4x4 displayRoot(ObjectNode& object)const{
        auto pose=object.worldTransform();
        if(air_.retainedRoot()==&object)pose.columns[3].xyz+=air_.displayOffset();
        return pose;
    }
    void clear(){air_.clear();ground_.clear();sea_.clear();stationAngles.clear();}
    bool restore(RemoteActorWorld143& actors,ObjectNode& root,uint32_t confirmed){
        return air_.restore(actors,root,confirmed)||ground_.restore(actors,root,confirmed)||sea_.restore(actors,root,confirmed);
    }
    void retainConfirmation(RemoteActorWorld143& actors,ObjectNode& root,uint32_t confirmed){
        if(ground_.retainedRoot()==&root)ground_.retainConfirmation(actors,root,confirmed);
        else if(sea_.retainedRoot()==&root)sea_.retainConfirmation(actors,root,confirmed);
        else if(air_.retainedRoot()==&root)air_.retainConfirmation(actors,root,confirmed);
    }
    bool advance(RemoteActorWorld143& actors,ObjectNode& root,const Terrain& terrain,
            const AiPlayerInput& input,float seconds,uint32_t sequence,bool deferCollision=false){
        // A BFSoldier also has an IPlayerControlObject runtime interface but
        // its template is not a vehicle PCO. FreeCamera has a separate owner.
        const auto* part=actors.owner(root);
        if(root.parent||!part||part->released()||!part->pco()||part->soldier()||!part->definition()->pco)return false;
        switch(part->definition()->pco->vehicleCategory){
            case 0:return ground_.advance(actors,root,terrain,input,seconds,sequence,deferCollision);
            case 1:return sea_.advance(actors,root,terrain,input,seconds,sequence,deferCollision);
            case 2:return air_.advance(actors,root,terrain,input,seconds,sequence,deferCollision);
            default:return false;
        }
    }
    void beforeInput(RemoteActorWorld143& actors,ObjectNode& root,uint32_t sequence){
        const auto* owner=actors.owner(root);
        if(root.parent||!owner||!owner->definition()->pco)return;
        switch(owner->definition()->pco->vehicleCategory){
            case 0:ground_.beforeInput(actors,root,sequence);break;
            case 1:sea_.beforeInput(actors,root,sequence);break;
            case 2:air_.beforeInput(actors,root,sequence);break;
        }
    }
    bool retains(const ObjectNode& root)const{
        return ground_.retainedRoot()==&root||sea_.retainedRoot()==&root||air_.retainedRoot()==&root;
    }
    bool contactsPendingFor(const ObjectNode& root)const{
        return ground_.pendingRoot()==&root||sea_.pendingRoot()==&root||air_.pendingRoot()==&root;
    }
    void finishContacts(RemoteActorWorld143& actors,const Terrain& terrain){
        if(ground_.pendingRoot())ground_.finish(actors,terrain);
        if(sea_.pendingRoot())sea_.finish(actors,terrain);
        if(air_.pendingRoot())air_.finishDeferredContacts(actors,terrain);
    }
};
}
