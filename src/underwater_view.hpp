// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "environment.hpp"
#include "finite_water_surface.hpp"
#include "front_music.hpp"
#include "sea_state.hpp"
#include <fstream>

namespace bf {
namespace waterWaves {
using simd::float2;
using simd::float4;
using std::clamp;
using std::sin;
#define OPENBF42_WATER_WAVES(...) __VA_ARGS__
#include "water_waves.inc"
#undef OPENBF42_WATER_WAVES
}

// A mod-local presentation choice. The normal water and fog settings are
// still used above the surface and the simulation keeps its authored water.
struct UnderwaterView {
    simd::float3 color;
    float visibility;
    static std::optional<UnderwaterView> load(const std::filesystem::path& mod){
        const auto path=fileWithinMod(mod,"openbf42/underwater.cfg");
        if(path.empty())return {};
        std::ifstream in(path);
        UnderwaterView result{};
        float r,g,b;
        std::string rgb,visibility,extra;
        demand(bool(in>>rgb>>r>>g>>b>>visibility>>result.visibility)&&rgb=="fogColor"&&visibility=="visibility"&&
               r>=0&&r<=1&&g>=0&&g<=1&&b>=0&&b<=1&&result.visibility>=1&&result.visibility<=1000&&!(in>>extra),
               ("Invalid underwater fogColor or visibility in "+path.string()).c_str());
        result.color={r,g,b};
        return result;
    }
};

inline float cameraWaterDepth(const Terrain& terrain,const WaterSurface& water,simd::float4 sea,simd::float3 eye){
    if(std::isfinite(terrain.waterBelowLevel)&&eye.y<terrain.facetedCollisionSurfaceAt(eye.x,eye.z).height)
        return std::max(0.f,terrain.waterBelowLevel-eye.y);
    if(terrain.finiteWater){
        const auto height=terrain.finiteWater->height(eye.x,eye.z);
        return height?std::max(0.f,*height-eye.y):0.f;
    }
    const float rise=terrain.waterLevel-water.level();
    if(!water.side()||!terrain.waterLevel||eye.y>=terrain.waterLevel+sea.y+sea.z+terrain.seaSwell)return 0;
    // The grid starts half a cell from the world origin. Wrap the source
    // cell, but evaluate its waves at the actual unwrapped render position.
    const auto grid=(eye.xz-128.f)/256.f;
    const auto gx=int(std::floor(grid.x)),gz=int(std::floor(grid.y));
    const unsigned mask=water.side()-1;
    const auto& cell=water.cells[(unsigned(gz)&mask)*water.side()+(unsigned(gx)&mask)];
    if(!water.shows(cell,rise))return 0;
    const unsigned n=cell.divisions;
    const auto p=(grid-simd::float2{float(gx),float(gz)})*float(n);
    const unsigned i=std::min(unsigned(p.x),n-1),j=std::min(unsigned(p.y),n-1);
    const float u=p.x-i,v=p.y-j;
    const auto origin=simd::float2{float(gx)*256,float(gz)*256}+(128.f-terrain.worldSize*.5f);
    auto offset=[&](unsigned x,unsigned z){
        const auto& vertex=cell.vertices[z*(n+1)+x];
        const auto at=origin+vertex.position.xz;const float depth=vertex.depth+rise;
        return waterWaves::waterWaveOffset(at,vertex.shoreDistance,depth,sea)
            +(terrain.seaSwell>0?terrain.seaSwell*swellmaths::seaSwellDepth(depth)*swellmaths::seaSwellAt(at.x,at.y,float(terrain.seaTime)):0.f);
    };
    // The renderer draws (d,b,c) and (c,b,a), split across b--c.
    const float b=offset(i+1,j),c=offset(i,j+1);
    const float wave=u+v<=1 ? (1-u-v)*offset(i,j)+u*b+v*c :
        (u+v-1)*offset(i+1,j+1)+(1-v)*b+(1-u)*c;
    const float surface=terrain.waterLevel+wave;
    if(surface<=eye.y||terrain.facetedCollisionSurfaceAt(eye.x,eye.z).height>=surface)return 0;
    return surface-eye.y;
}
}
