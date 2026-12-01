// SPDX-License-Identifier: GPL-3.0-or-later
#include "terrain.hpp"
#include "mesh_landscape.hpp"
#include <cmath>
#include <stdexcept>
#pragma STDC FP_CONTRACT OFF

namespace bf {
namespace {
simd::float3 cross(simd::float3 a,simd::float3 b) {
    float x=a.z*b.y,y=a.x*b.z,z=a.y*b.x;
    return {std::fma(a.y,b.z,-x),std::fma(a.z,b.x,-y),std::fma(a.x,b.y,-z)};
}
simd::float3 originalNormalize(simd::float3 n) {
    float nn=std::fma(n.x,n.x,n.y*n.y);nn=std::fma(n.z,n.z,nn);
    constexpr float epsilon=1.1920928955078125e-7f; // 0x8eff58
    if(std::abs(nn-1.0f)<epsilon)return n;
    if(std::abs(nn)<epsilon)return {0,0,0};
    // The retail helper calls double sqrt, rounds it to float, then divides.
    return n*(1.0f/float(std::sqrt(double(nn))));
}
Terrain::SurfaceSample collisionFacet(const Terrain& t,float x,float z) {
    if(t.landscape){
        auto hit=t.landscape->at(x,z);
        if(hit)return {hit->height,hit->normal};
        return {t.landscape->lowerBound,{0,1,0}};
    }
    auto side=t.side;float worldSize=t.worldSize,yScale=t.yScale;const auto& heightSamples=t.heightSamples;
    // Native API bounds, not original behavior. Runtime Phong mode is outside
    // this explicit faceted query. Require original samples, never reconstruct
    // them from the viewer's already rounded world-space heights.
    if(side<2||side>4096||(side&(side-1))||heightSamples.size()!=size_t(side)*side||
       !std::isfinite(worldSize)||worldSize<side||worldSize>100000||worldSize!=std::floor(worldSize)||
       !std::isfinite(yScale)||yScale<=0||yScale>1000)
        throw std::invalid_argument("Unsupported collision heightmap");
    // PatchTerrain::init 0x2e4264..0x2e42f4 uses integer horizontal spacing.
    float cell=float(uint32_t(worldSize)/side),inverse=1.0f/cell,vertical=yScale*0.00390625f;
    float fx=x*inverse,fz=z*inverse;
    if(!std::isfinite(fx)||!std::isfinite(fz)||double(fx)<-2147483648.0||double(fz)<-2147483648.0||
       double(fx)>2147483646.0||double(fz)>2147483646.0)
        throw std::invalid_argument("Unsupported collision coordinate");
    // 0x2e7d64..0x2e7dd0 truncates toward zero, including negative positions.
    int32_t ix=int32_t(fx),iz=int32_t(fz);
    float u=fx-float(ix),v=fz-float(iz);
    auto raw=[&](int32_t px,int32_t pz) {
        // HeightMap::getHeight 0x305ef4..0x305f18 masks BOTH coordinates.
        return float(heightSamples[(uint32_t(pz)&(side-1))*side+(uint32_t(px)&(side-1))]);
    };
    float a=raw(ix,iz),b=raw(ix+1,iz),c=raw(ix,iz+1),d=raw(ix+1,iz+1);
    float base,change;simd::float3 normal;
    if((uint32_t(ix)^uint32_t(iz))&1) {
        float oneMinusU=1.0f-u;
        if(oneMinusU>v) { // 0x2e7df0: equality takes the opposite triangle.
            base=a;float zChange=v*(c-a);change=std::fma(u,b-a,zChange);
            normal=cross(simd::float3{0,vertical*(c-a),cell},simd::float3{cell,vertical*(b-a),0});
        } else {
            base=d;float zChange=(1.0f-v)*(b-d);change=std::fma(oneMinusU,c-d,zChange);
            normal=cross(simd::float3{0,vertical*(b-d),-cell},simd::float3{-cell,vertical*(c-d),0});
        }
    } else if(u<=v) { // 0x2e82b4: equality keeps the c/a/d triangle.
        base=c;float zChange=(1.0f-v)*(a-c);change=std::fma(u,d-c,zChange);
        normal=cross(simd::float3{cell,vertical*(d-c),0},simd::float3{0,vertical*(a-c),-cell});
    } else {
        base=b;float zChange=v*(d-b);change=std::fma(1.0f-u,a-b,zChange);
        normal=cross(simd::float3{-cell,vertical*(a-b),0},simd::float3{0,vertical*(d-b),cell});
    }
    float height=vertical*(base+change);
    return {height,originalNormalize(normal)};
}
}
Terrain::SurfaceSample Terrain::facetedCollisionSurfaceAt(float x,float z) const {
    if(!std::isfinite(seaFloorLevel))throw std::invalid_argument("Unsupported collision sea floor");
    auto sample=collisionFacet(*this,x,z);
    // All four branches substitute the template sea floor only for exact zero.
    // The triangle normal is retained even when that height is substituted.
    if(!landscape&&sample.height==0)sample.height=seaFloorLevel;
    return sample;
}
simd::float3 Terrain::collisionNormalAt(float x,float z) const {
    // 0x2e7640..0x2e7d3c uses the same raw-height edges, diagonal choices and
    // normalization as faceted getHeightAndNormal. No sea floor is consulted.
    return collisionFacet(*this,x,z).normal;
}
}
