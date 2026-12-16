// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "terrain.hpp"
#include "camera.hpp"
#include "collision_transform.hpp"
#include "scene.hpp"
#include "projectile_contacts.hpp"
#include <algorithm>
#include <cmath>

namespace bf {
struct MatchOrbit {
    float yaw=0,pitch=.26f,distance=7;
    void drag(float dx,float dy){
        yaw=std::remainder(yaw-dx*.007f,6.2831853f);
        pitch=std::clamp(pitch+dy*.007f,-1.48f,1.48f);
    }
    void zoom(float delta){distance=std::clamp(distance*std::exp(std::clamp(-delta*.10f,-2.f,2.f)),1.2f,450.f);}
    M4 camera(const Terrain& terrain,V3 pivot) const{
        const float clearance=.32f;
        auto floor=[&](V3 p){return terrain.facetedCollisionSurfaceAt(p.x,p.z).height+clearance;};
        pivot.y=std::max(float(pivot.y),floor(pivot)+.03f);
        const V3 arm={std::sin(yaw)*std::cos(pitch),std::sin(pitch),std::cos(yaw)*std::cos(pitch)};
        auto probe=pivot;probe.y-=clearance;
        float reach=distance;
        if(auto hit=originalPointProjectileTerrainRay(terrain,probe,arm*distance))
            reach=std::clamp(float(simd_distance(probe,hit->point))-.03f,0.f,distance);
        auto eye=pivot+arm*reach;
        eye.y=std::max(float(eye.y),floor(eye));
        return originalRigidInverse(viewMatrix(eye,eye-arm));
    }
};
}
