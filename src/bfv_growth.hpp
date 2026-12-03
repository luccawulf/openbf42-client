// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "engine_uniform.hpp"
#include "terrain.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace bf {
struct BfvGrowthType {
    std::string name;
    float probability=1,minScale=1,maxScale=1,normalScale=1;
    float minRadiusDistToEquals=1,minRadiusDistToOthers=1,radius=0;
    int vertices=0,indices=0;
    float minRotation=-180,maxRotation=180;
    bool uniformScale=false,uniformRotation=true,signedScale=false,signedRotation=false;
};
using BfvGrowthMaterials=std::array<std::vector<BfvGrowthType>,16>;
struct BfvGrowthPlacement {
    const BfvGrowthType* type;
    simd::float3 position,right,up,forward;
    float scale;
    simd::float4x4 matrix()const {
        return {simd_make_float4(right*scale,0),simd_make_float4(up*scale,0),
                simd_make_float4(forward*scale,0),simd_make_float4(position,1)};
    }
};
inline float bfvGrowthRandomRange(uint32_t& seed,float lo,float hi,bool uniform,bool signedValue){
    const float sign=signedValue && originalEngineUniform(seed)<=.5f?-1.f:1.f;
    return sign*(uniform?lo+(hi-lo)*originalEngineUniform(seed):lo);
}
// BFV 0x75df30, 0x760120. Both growth managers call this with their own patch
// sizes and geometry budgets. Two attempts are counted when a candidate survives.
template<class Material,class Surface>
std::vector<BfvGrowthPlacement> generateBfvGrowthPatch(int x,int z,float width,int vertices,int indices,
    const BfvGrowthMaterials& materials,Material materialAt,Surface surfaceAt){
    uint32_t seed=(23u+13u*uint32_t(x)+4711u*uint32_t(z))&0x7fffffffu;
    std::vector<BfvGrowthPlacement> items;
    const int attempts=vertices/8;
    for(int attempt=0;attempt<attempts;++attempt){
        float px=x*width+originalEngineUniform(seed)*width;
        float pz=z*width+originalEngineUniform(seed)*width;
        float roll=originalEngineUniform(seed);
        const auto& choices=materials.at(materialAt(px,pz));
        const BfvGrowthType* selected=nullptr;
        for(const auto& choice:choices){
            if(roll<choice.probability){selected=&choice;break;}
            roll-=choice.probability;
        }
        if(!selected)continue;
        const auto& t=*selected;
        if(t.vertices>vertices||t.indices>indices)break;
        float scale=bfvGrowthRandomRange(seed,t.minScale,t.maxScale,t.uniformScale,t.signedScale);
        float yaw=bfvGrowthRandomRange(seed,t.minRotation,t.maxRotation,t.uniformRotation,t.signedRotation)*
                  (3.14159265358979323846f/180.f);
        const auto surface=surfaceAt(px,pz);
        const simd::float3 pos={px,surface.height,pz};
        bool overlaps=false;
        for(const auto& other:items){
            const bool same=t.name==other.type->name;
            float radius=t.radius*scale*(same?t.minRadiusDistToEquals:t.minRadiusDistToOthers)+
                other.type->radius*other.scale*(same?other.type->minRadiusDistToEquals:other.type->minRadiusDistToOthers);
            if(simd_distance_squared(pos.xz,other.position.xz)<radius*radius){overlaps=true;break;}
        }
        if(overlaps)continue;
        const auto n=surface.normal;
        const auto up=simd_normalize(simd::float3{n.x*t.normalScale,n.y,n.z*t.normalScale});
        // 0x69f7e0 normalizes up and the initial forward, then retains
        // the lengths produced by both cross products on sloping ground.
        const auto direction=simd_normalize(simd::float3{std::sin(yaw),0,std::cos(yaw)});
        const auto right=simd_cross(up,direction);
        items.push_back({selected,pos,right,up,simd_cross(right,up),scale});
        vertices-=t.vertices;indices-=t.indices;
        ++attempt;
    }
    return items;
}
inline constexpr std::array<const char*,16> bfvGrowthMaterialNames={"default","water","dryGrass","juicyGrass",
    "dryDirt","wetDirt","mud","deathMaterial","gravel","muddyWater","drySand","wetSand","rock","sandRoad","dirtRoad","pavelRoad"};
}
