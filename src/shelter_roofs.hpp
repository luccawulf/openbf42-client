// SPDX-License-Identifier: GPL-3.0-or-later
// The roofs of a map's scenery (shelter_map.hpp): the collision shapes of what never moves, but for the
// trees, whose leaves let the weather through.
#pragma once
#include "scene.hpp"
#include "shelter_map.hpp"
#include "terrain.hpp"

namespace bf {
inline ShelterRoofs sceneRoofs(const Scene& scene,const Terrain& terrain){
    ShelterRoofs r;r.low=terrain.waterLevel;
    for(float h:terrain.heights)r.low=std::min(r.low,h);
    r.low-=2;
    for(const auto& c:scene.colliders){
        if(c.sceneInstance<scene.instances.size()){
            const auto& i=scene.instances[c.sceneInstance];if(i.moving||i.treeSway||i.bfvForest)continue;
        }
        for(const auto& t:c.triangles)r.add(t.a,t.b,t.c);
    }
    return r;
}
}
