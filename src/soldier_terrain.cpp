// SPDX-License-Identifier: GPL-3.0-or-later
#include "soldier_terrain.hpp"
#include <cmath>
#include <stdexcept>

namespace bf {
namespace {
void finite(simd::float3 p) {
    for(unsigned i=0;i<3;++i)if(!std::isfinite(p[i]))throw std::invalid_argument("Non-finite terrain contact input");
}
}
void TerrainIntersectionMean::add(simd::float3 worldPoint) {
    const float previous=float(count++);
    for(unsigned axis=0;axis<3;++axis)point[axis]=std::fma(point[axis],previous,worldPoint[axis])/float(count);
}
TerrainPointGate soldierTerrainPointGate(uint32_t groups,bool hasVertices,unsigned count,
    simd::float3 position,const std::optional<TerrainBroadPhaseGeometry>& geometry,
    const std::function<float(float,float)>& heightAt) {
    // 0x3cb00..0x3cb5c, 0x3cc80..0x3cc9c. The count tested here is
    // BEFORE the soldier class branch replaces the loop count with five.
    if(groups&1)return TerrainPointGate::DisabledCollisionGroup;
    if(!hasVertices||!count)return TerrainPointGate::NoVertices;
    if(count<=10||!geometry)return TerrainPointGate::CheckVertices;
    finite(position);finite(geometry->minimum);finite(geometry->maximum);finite(geometry->forward);
    if(!heightAt)throw std::invalid_argument("Missing broad-phase terrain query");
    const auto& g=*geometry;
    // 0x3ce00..0x3ce84. Z extents select the two centers; only XY
    // extents set the padded radius. Do not substitute a sphere/AABB test.
    float x=std::max(std::fabs(g.minimum.x),std::fabs(g.maximum.x));
    float y=std::max(std::fabs(g.minimum.y),std::fabs(g.maximum.y));
    float radius=std::min(std::max(x,y)*1.4299999475479126f,30.0f);
    auto outside=[&](float z) {
        simd::float3 endpoint;
        for(unsigned axis=0;axis<3;++axis){float offset=g.forward[axis]*z;endpoint[axis]=position[axis]+offset;}
        float height=heightAt(endpoint.x,endpoint.z);
        if(!std::isfinite(height))throw std::invalid_argument("Non-finite broad-phase height");
        float bottom=endpoint.y-radius;float difference=bottom-height;
        return difference>0;
    };
    // 0x3d008..0x3d074: max-Z endpoint first, lazy second query, strict >.
    if(!outside(g.maximum.z)||!outside(g.minimum.z))return TerrainPointGate::CheckVertices;
    return TerrainPointGate::AboveBroadPhase;
}
template<class Points>
static unsigned visitTerrainPoints(const Terrain& terrain,const Points& points,unsigned pointCount,
    simd::float3x3 rotation,simd::float3 position,
    const std::function<simd::float3(simd::float3)>& tangentSpeedAt,
    const std::function<void(const SoldierTerrainContact&)>& accept,float* minimum=nullptr,bool checkSolid=true) {
    finite(position);for(unsigned i=0;i<3;++i)finite(rotation.columns[i]);
    if(!tangentSpeedAt||!accept)throw std::invalid_argument("Missing contact callback");
    unsigned count=0;
    for(unsigned i=0;i<pointCount;++i) {
        auto local=points[i].position;simd::float3 world;
        // Original matrix multiply: Y term, fused X, fused Z, then translation.
        for(unsigned axis=0;axis<3;++axis) {
            float value=rotation.columns[1][axis]*local.y;
            value=std::fma(rotation.columns[0][axis],local.x,value);
            value=std::fma(rotation.columns[2][axis],local.z,value);
            world[axis]=value+position[axis];
        }
        if(minimum)*minimum=std::min(*minimum,world.y);
        if(!checkSolid)continue;
        auto surface=terrain.facetedCollisionSurfaceAt(world.x,world.z);
        float penetration=world.y-surface.height;
        if(penetration>0)continue; // Equality is a contact.
        simd::float3 point={world.x,surface.height,world.z};
        auto velocity=tangentSpeedAt(point);finite(velocity);
        float squared=std::fma(velocity.x,velocity.x,velocity.y*velocity.y);
        squared=std::fma(velocity.z,velocity.z,squared);
        // 0x3d27c..0x3d2ec: handleCollision is gated; impulseOn is not.
        accept({i,point,point-position,velocity,surface.normal,penetration,
            points[i].material,terrain.materialAt(point.x,point.z),squared>0.10000000149011612f});
        ++count;
    }
    return count;
}
unsigned visitSoldierTerrainContacts(const Terrain& terrain,const SoldierCollisionPoints& body,
    simd::float3x3 rotation,simd::float3 position,
    const std::function<simd::float3(simd::float3)>& speed,
    const std::function<void(const SoldierTerrainContact&)>& accept) {
    return visitTerrainPoints(terrain,body.points(),body.terrainPointCount,rotation,position,speed,accept);
}
unsigned visitVehicleTerrainContacts(const Terrain& terrain,const std::vector<CollisionVertex>& points,
    simd::float3x3 rotation,simd::float3 position,
    const std::function<simd::float3(simd::float3)>& speed,
    const std::function<void(const SoldierTerrainContact&)>& accept) {
    // checkVsTerrain 0x3cc80..0x3cc9c: 1..3 vertices check only entry zero.
    unsigned count=points.size();if(count>0&&count<=3)count=1;
    return visitTerrainPoints(terrain,points,count,rotation,position,speed,accept);
}

VehicleTerrainResult visitVehicleTerrainAndWater(const Terrain& terrain,const std::vector<CollisionVertex>& points,
    simd::float3x3 rotation,simd::float3 position,TerrainPointGate gate,
    const std::function<simd::float3(simd::float3)>& speed,const std::function<void(const SoldierTerrainContact&)>& accept){
    // 3cc80..3cc94 selects entry zero for meshes with one to three vertices.
    // 3d3fc..3d504 retains the minimum Y even when the terrain broad phase
    // skips the height queries, then calls the checked node's immersion setter.
    const size_t count=points.size()<=3?std::min<size_t>(1,points.size()):points.size();
    float minimum=1000000.f;
    const auto contacts=visitTerrainPoints(terrain,points,unsigned(count),rotation,position,speed,accept,&minimum,
        gate==TerrainPointGate::CheckVertices);
    return {contacts,std::max(terrain.waterLevelAt(position)-minimum,0.f)};
}

}
