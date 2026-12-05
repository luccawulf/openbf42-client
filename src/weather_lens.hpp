// SPDX-License-Identifier: GPL-3.0-or-later
// The drops on the lens (weather_lens.inc), worked out once a frame here and drawn as small squares
// (lensVertex, lensFragment): the cost follows the drops, not the whole view.
#pragma once
#include <simd/simd.h>
#include <cmath>
#include <vector>

namespace bf {
namespace lens {
using simd::float2;using std::floor;
inline float2 lensVec2(float x,float y){float2 v;v.x=x;v.y=y;return v;}
#define OPENBF42_WEATHER_LENS(...) __VA_ARGS__
#include "weather_lens.inc"
#undef OPENBF42_WEATHER_LENS
}
// The view in its heights: x from 0 to its width over its height, y from 0 at the top to 1. A drop:
// its middle (x, y), its radius, how much of it there is (0 to 1). A running drop: its column's
// middle and its head (x, y), the column's width as a negative radius, and the column's number.
inline constexpr float lensBigSquare=.085f,lensSmallSquare=.045f,lensColumn=.03f;
inline std::vector<simd::float4> lensDropsNow(float aspect,float time,float rain){
    std::vector<simd::float4> drops;
    const struct {float cell,salt,pace;} layers[2]={{lensBigSquare,0,1},{lensSmallSquare,1,1.13f}};
    for(const auto& layer:layers){
        const float t=time*layer.pace;const int across=int(std::ceil(aspect/layer.cell)),down=int(std::ceil(1/layer.cell));
        for(int j=0;j<down;++j)for(int i=0;i<across;++i){
            const float x=float(i)+layer.salt*101,y=float(j);
            const float life=lens::lensDropLife(x,y,t,rain);if(life<=0)continue;
            const auto at=lens::lensDropPlace(x,y,t);const float size=lens::lensDropSize(x,y,t)*std::sqrt(life);
            drops.push_back(simd::float4{(float(i)+at.x)*layer.cell,(float(j)+at.y)*layer.cell,size*layer.cell,life});
        }
    }
    const int columns=int(std::ceil(aspect/lensColumn));
    for(int c=0;c<columns;++c){
        const float y=lens::lensRunnerAt(float(c),time,rain);
        if(y>=0)drops.push_back(simd::float4{(float(c)+.5f)*lensColumn,y,-lensColumn,float(c)});
    }
    return drops;
}
}
