// SPDX-License-Identifier: GPL-3.0-or-later
// What the GPU does with the Enhanced water's tiles, for tests and preview pictures: wrapping
// bilinear samples, blended between two mipmap levels.
#pragma once
#include "dds.hpp"
#include <simd/simd.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace bf {
inline simd::float4 sampleTileLevel(const Image& image,simd::float2 uv){
    const float x=uv.x*image.width-.5f,y=uv.y*image.height-.5f;
    const float x0=std::floor(x),y0=std::floor(y),fx=x-x0,fy=y-y0;
    const long w=image.width,h=image.height;
    auto at=[&](long px,long py,int c){px=((px%w)+w)%w;py=((py%h)+h)%h;return image.rgba[(size_t(py)*w+px)*4+c]/255.f;};
    const long ix=long(x0),iy=long(y0);
    simd::float4 out;
    for(int c=0;c<4;++c)out[c]=(at(ix,iy,c)*(1-fx)+at(ix+1,iy,c)*fx)*(1-fy)+(at(ix,iy+1,c)*(1-fx)+at(ix+1,iy+1,c)*fx)*fy;
    return out;
}
// lod as the GPU works it out: log2 of how many texels one pixel spans, plus any bias.
inline simd::float4 sampleTile(const std::vector<Image>& levels,simd::float2 uv,float lod){
    lod=std::clamp(lod,0.f,float(levels.size()-1));
    const size_t low=size_t(lod),high=std::min(low+1,levels.size()-1);const float t=lod-float(low);
    return sampleTileLevel(levels[low],uv)*(1-t)+sampleTileLevel(levels[high],uv)*t;
}
}
