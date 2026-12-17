// SPDX-License-Identifier: GPL-3.0-or-later
// Battle Royale's plane as something to draw: the parts of one of the game's own aircraft in flight, its wheels up and
// its propellers turning.
#pragma once
#include "object_graph.hpp"
#include "vehicle_model.hpp"
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
namespace bf {
struct RoyalePlanePart {
    std::string mesh;V3 scale={1,1,1};
    M4 at=matrix_identity_float4x4; // in the plane, or under its propeller's hub
    M4 hub=matrix_identity_float4x4;
    bool turns=false;
    M4 pose(float angle)const{
        if(!turns)return at;
        M4 turn=matrix_identity_float4x4;const float c=std::cos(angle),s=std::sin(angle);
        turn.columns[0].xyz=V3{c,s,0};turn.columns[1].xyz=V3{-s,c,0};
        return originalMatrixMultiply(originalMatrixMultiply(at,turn),hub);
    }
};
// How far one sees from so high over the ground: a level's fog is made for men who stand in it, and from the plane there
// would be nothing but fog.
template<class Fog>Fog royaleSight(Fog fog,float height){
    const float high=std::clamp((height-35)/150,0.f,1.f),share=high*high*(3-2*high);if(share<=0)return fog;
    const float sight=std::max(fog.viewDistance,std::min(2600.f,fog.viewDistance+height*3));
    const auto blend=[&](float from,float to){return from+(to-from)*share;};
    fog.start=blend(fog.start,std::max(fog.start,sight*.3f));fog.end=blend(fog.end,std::max(fog.end,sight));
    fog.viewDistance=blend(fog.viewDistance,sight);return fog;
}
inline std::vector<RoyalePlanePart> royalePlane(const VehicleModel& plane){
    const auto under=[&](size_t node,size_t above){for(int n=int(node);n>=0;n=plane.nodes[size_t(n)].parent)if(size_t(n)==above)return true;return false;};
    const auto stowed=[&](size_t node){ // the wheels, and guns nobody is at
        for(int n=int(node);n>=0;n=plane.nodes[size_t(n)].parent){
            const auto& p=plane.nodes[size_t(n)];
            if(p.type=="landinggear"||p.type=="spring"||p.type=="firearms"||p.name.find("gear")!=std::string::npos||p.name.find("wheel")!=std::string::npos)return true;
        }
        return false;
    };
    std::vector<RoyalePlanePart> parts;
    for(size_t i=0;i<plane.nodes.size();++i){
        const auto& n=plane.nodes[i];if(n.mesh.empty()||!n.initiallyVisible()||stowed(i))continue;
        if(std::any_of(plane.engineRender.begin(),plane.engineRender.end(),[&](const auto& e){return under(i,e.lodNode);}))continue;
        // Seen from outside: what has a nearer shape for whoever sits behind it shows its farther one.
        const auto far=std::find_if(plane.distanceRender.begin(),plane.distanceRender.end(),[&](const auto& d){return n.parent>=0&&size_t(n.parent)==d.lodNode&&!d.levels.empty();});
        if(far!=plane.distanceRender.end()){
            const auto& seen=far->levels.back();if(!seen.mesh.empty())parts.push_back({seen.mesh,seen.meshScale,originalMatrixMultiply(seen.relative,plane.nodes[far->lodNode].model)});
            continue;
        }
        parts.push_back({n.mesh,n.meshScale,n.model});
    }
    for(const auto& e:plane.engineRender){
        if(e.levels.empty())continue;
        std::vector<M4> poses;
        for(const auto& n:e.levels.back()){
            poses.push_back(n.parent<0?n.relative:originalMatrixMultiply(n.relative,poses.at(size_t(n.parent))));
            if(n.mesh.empty()||!n.initiallyVisible())continue;
            RoyalePlanePart p{n.mesh,n.meshScale,poses.back()};p.hub=plane.nodes[e.lodNode].model;p.turns=true;parts.push_back(std::move(p));
        }
    }
    return parts;
}
}
