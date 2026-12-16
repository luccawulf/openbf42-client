// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "vehicle_physics.hpp"
namespace bf {
struct WinchCargo {
    size_t model=0,node=0;
    bool operator==(const WinchCargo& other)const{return model==other.model&&node==other.node;}
};
struct WinchWireLink {
    PositionalPhysics linear;
    VehicleRotation angular;
    simd::float3x3 basis=matrix_identity_float3x3;
};
struct WinchLoad {
    VehicleRootPhysics& body;
    M4 root;
    V3 hook;
    float height,width,length,towingMass;
};
struct VehicleWinch {
    size_t model=0,node=0;
    float length=0,maximum=0,hookTime=0,timeLeft=0,rehook=0;
    bool releasedSinceAttach=false,motor=false,overloaded=false;
    std::optional<WinchCargo> candidate,cargo;
    // Retail allocates link zero at the hook end and pays new links out at the drum.
    std::vector<WinchWireLink> wire;
    std::vector<V3> joints;
    void reel(V3 anchor,V3 velocity,V3 acceleration,float speed,float dt,float linkLength,unsigned limit,bool extend);
    void updateCable(V3 anchor,VehicleRootPhysics& carrier,float carrierMass,const VehicleWinchLink&,
                     GeometryBounds bounds,float angularStiffness,float maxTension,float gravity,float dt,
                     WinchLoad* load,std::optional<V3> candidateHook,const std::function<float(V3)>& floor);
    V3 tip(float linkLength)const;
    std::vector<M4> linkPoses(V3 right) const;
};
}
