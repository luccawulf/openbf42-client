// SPDX-License-Identifier: GPL-3.0-or-later
// How high above the sea a map's dry places stand (0.24.0): its spawn points, its flags and where its
// land vehicles appear, for seaRiseLimit (sea_state.hpp). What stands in the water already, or on a ship,
// doesn't count.
#pragma once
#include "conquest.hpp"
#include "sea_state.hpp"
#include "soldier_lifecycle.hpp"
#include "terrain.hpp"
#include "vehicle_model.hpp"

namespace bf {
inline std::vector<float> seaDryHeights(const Terrain& terrain,const SoldierSpawnCatalog& spawns,const ConquestCatalog* conquest,const VehicleModels& vehicles){
    std::vector<float> out;
    auto ground=[&](V3 p){return terrain.facetedCollisionSurfaceAt(p.x,p.z).height;};
    // On the ground (or a step above it) its ground counts; on a pier or a roof, its own height.
    auto place=[&](V3 p){const float g=ground(p),feet=std::fabs(p.y-g)<3?g:p.y;if(feet>terrain.waterLevel)out.push_back(feet-terrain.waterLevel);};
    for(const auto& s:spawns.points)if(s.vehicle<0)place(s.authoredWorld.columns[3].xyz);
    if(conquest)for(const auto& p:conquest->points)place(p.position);
    for(const auto& v:vehicles.vehicles){ // an aircraft or a car waiting on the ground; a boat's berth is water already
        if(!v.spawnPlacement||v.spawnPlacement->parent)continue;
        const V3 p=v.spawnPlacement->relative.columns[3].xyz;const float g=ground(p);
        if(g>terrain.waterLevel&&std::fabs(p.y-g)<4)out.push_back(g-terrain.waterLevel);
    }
    return out;
}
}
