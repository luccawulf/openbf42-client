// SPDX-License-Identifier: GPL-3.0-or-later
// What the Enhanced water takes from each map: the sky it reflects and the way its
// waves run. Plain C++ so it can be tested on any machine.
#pragma once
#include "dds.hpp"
#include <simd/simd.h>
#include <algorithm>
#include <cmath>

namespace bf {
// The average colour of a picture, 0 to 1. Black for an empty one.
inline simd::float3 averageColour(const Image& image){
    const size_t pixels=size_t(image.width)*image.height;
    simd::float3 sum{0,0,0};
    if(!pixels||image.rgba.size()<pixels*4)return sum;
    double red=0,green=0,blue=0;
    for(size_t i=0;i<pixels;++i){red+=image.rgba[i*4];green+=image.rgba[i*4+1];blue+=image.rgba[i*4+2];}
    const double scale=1./(255.*double(pixels));
    sum.x=float(red*scale);sum.y=float(green*scale);sum.z=float(blue*scale);
    return sum;
}
// The water's own colour for a map: what its two water textures multiply to on average, as the
// original draws them, made 1.8 times as colourful at the same brightness. Grey stays grey.
inline simd::float3 waterHue(simd::float3 layer1,simd::float3 layer2){
    const simd::float3 plain=layer1*layer2;
    const float luma=plain.x*.3f+plain.y*.59f+plain.z*.11f;
    simd::float3 hue;
    for(int i=0;i<3;++i)hue[i]=std::max(0.f,luma+(plain[i]-luma)*1.8f);
    return hue;
}
// The waves run the way the map's water texture scrolls. A map without a direction gets a fixed one.
inline simd::float2 waterWind(simd::float2 scroll){
    const float length=std::sqrt(scroll.x*scroll.x+scroll.y*scroll.y);
    simd::float2 wind;
    if(!(length>1e-4f)){wind.x=.6f;wind.y=.8f;return wind;}
    wind.x=scroll.x/length;wind.y=scroll.y/length;return wind;
}
}
