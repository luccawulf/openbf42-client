// SPDX-License-Identifier: GPL-3.0-or-later
#include "projectile_contacts.hpp"
#include "finite_water_surface.hpp"
#include "explosion_queries.hpp"
#include "mesh_landscape.hpp"
#include <cmath>
#pragma STDC FP_CONTRACT OFF
namespace bf {
namespace {
using V3=simd::float3;
float dot(V3 a,V3 b){return std::fma(a.z,b.z,std::fma(a.x,b.x,a.y*b.y));}
void finite(V3 v){for(unsigned axis=0;axis<3;++axis)demand(std::isfinite(v[axis]),"Nonfinite point projectile query");}
void validate(const PointProjectileFrame& frame){finite(frame.position);finite(frame.rootPosition);finite(frame.velocity);demand(std::isfinite(frame.seconds)&&frame.seconds>=0,"Invalid point projectile timestep");}
}
PointProjectileSweep originalPointProjectileSweep(const PointProjectileFrame& f,V3 targetVelocity){
    validate(f);finite(targetVelocity);V3 displacement;
    for(unsigned axis=0;axis<3;++axis){float source=f.velocity[axis]*f.seconds,target=targetVelocity[axis]*f.seconds;displacement[axis]=source-target;displacement[axis]+=f.position[axis]-f.rootPosition[axis];}
    return {f.position-displacement,displacement};
}
bool originalPointProjectileSolidMaterial(uint32_t material){return material!=90;}
std::optional<CollisionMeshHit> originalPointProjectileTerrainRay(const Terrain& terrain,V3 start,V3 displacement){
    return originalTerrainVectorRay(terrain,V3{0,0,0},start,displacement);
}
std::optional<CollisionMeshHit> originalTerrainVectorRay(const Terrain& terrain,V3 matrixOrigin,V3 start,V3 displacement){
    finite(matrixOrigin);finite(start);finite(displacement);
    if(terrain.landscape){
        auto hit=terrain.landscape->intersect(start,displacement);
        if(!hit)return {};
        return CollisionMeshHit{hit->point,hit->normal,-hit->penetration,-hit->penetration,
            terrain.materialAt(hit->point.x,hit->point.z),0};
    }
    demand(terrain.side>=2&&terrain.side<=8192&&std::isfinite(terrain.worldSize)&&terrain.worldSize>=terrain.side&&terrain.worldSize<=100000&&terrain.worldSize==std::floor(terrain.worldSize)&&
        std::isfinite(terrain.yScale)&&terrain.yScale>0&&terrain.yScale<=1000,"Unsupported original point terrain scale");
    float horizontal=float(uint32_t(terrain.worldSize)/terrain.side),inverse=1.f/horizontal,vertical=terrain.yScale*.00390625f;
    V3 end=start+displacement;
    V3 rawStart{start.x*inverse,start.y/vertical,start.z*inverse},rawEnd{end.x*inverse,end.y/vertical,end.z*inverse};
    V3 rawDirection{displacement.x*inverse,displacement.y/vertical,displacement.z*inverse};
    auto raw=originalHeightMapRay(terrain,rawStart,rawEnd,rawDirection);if(!raw)return {};
    V3 point{raw->x*horizontal,raw->y*vertical,raw->z*horizontal};auto normal=terrain.collisionNormalAt(point.x,point.z);
    float distance=dot(normal,(end-point)-matrixOrigin),projection=dot(displacement,normal);
    if(!(double(projection)<-1e-5&&distance<=0))return {};
    return CollisionMeshHit{point,normal,distance,distance,terrain.materialAt(point.x,point.z),0};
}
void PointProjectileContacts::considerObject(const PointProjectileFrame& f,uint64_t target,V3 targetPosition,V3 targetVelocity,
    const PointProjectileFaceQuery& query,const std::function<V3(V3)>& tangent){
    demand(target!=0&&bool(query)&&bool(tangent),"Missing point projectile target query");finite(targetPosition);
    auto sweep=originalPointProjectileSweep(f,targetVelocity);auto hit=query(1,sweep.start,sweep.displacement,0);if(!hit)return;
    auto delta=hit->point-f.position;float distance=dot(delta,delta);
    // Original ble rejects equality; selected material 90 is rejected even
    // when a non-StandardMesh provider did not apply the query's filter.
    if(distance<=distance_||!originalPointProjectileSolidMaterial(hit->material))return;
    auto relative=f.velocity-tangent(hit->point);
    distance_=distance;hit_=PointProjectileHit{target,hit->point,hit->normal,relative,f.position,targetPosition,distance,hit->normalDistance,hit->material};
}
std::optional<float> PointProjectileContacts::considerTerrain(const PointProjectileFrame& f,const Terrain& terrain,uint32_t groups){
    if(groups&1)return {};validate(f);float immersion=0;
    V3 displacement=f.velocity*f.seconds,start=f.position-displacement;
    auto hit=originalPointProjectileTerrainRay(terrain,start,displacement);
    if(hit){auto delta=hit->point-f.position;float distance=dot(delta,delta);
        if(!(distance<=distance_)){distance_=distance;hit_=PointProjectileHit{0,hit->point,hit->normal,f.velocity,f.position,V3{0,0,0},distance,hit->normalDistance,hit->material};}
        // Water is not queried after a terrain intersection above its level,
        // even when another object had already won the distance comparison.
        if(!terrain.finiteWater&&hit->point.y>terrain.waterLevelAt(hit->point.x,hit->point.z))return immersion;
    }
    float currentY=f.position.y;
    std::optional<float> crossing;
    float fromWater=currentY-terrain.waterLevelAt(f.position);
    if(terrain.finiteWater)crossing=terrain.finiteWater->entryFraction(start,f.position);
    else if(const float surface=terrain.waterLevelAt(f.position.x,f.position.z);currentY<=surface&&surface<=start.y)crossing=1.f-fromWater/(currentY-start.y);
    if(crossing){
        float fraction=*crossing;V3 point;
        for(unsigned axis=0;axis<3;++axis){float advance=displacement[axis]*fraction;point[axis]=start[axis]+advance;}
        auto delta=point-f.position;float distance=dot(delta,delta);
        if(!(distance<=distance_)){
            immersion=std::max(-fromWater,0.f);distance_=distance;float length=float(std::sqrt(double(dot(displacement,displacement))));
            float remaining=(1.f-fraction)*length;
            hit_=PointProjectileHit{0,point,V3{0,1,0},f.velocity,f.position,V3{0,0,0},distance,remaining,1};
        }
    }
    return immersion;
}
std::optional<PointProjectileHit> PointProjectileContacts::take(){auto hit=std::move(hit_);hit_.reset();distance_=-1;return hit;}
}
