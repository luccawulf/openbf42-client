// SPDX-License-Identifier: GPL-3.0-or-later
// The sky the Enhanced water reflects (0.12.0): a picture of the map's sky all round, from overhead
// down to the horizon, made when the map loads from the painted sky box (or the Clean sky), so the
// water shows the sky's own clouds and colours instead of a blend from the fog to one sky colour.
// x goes round the horizon from +z through +x, y from overhead (0) down to the horizon (1), as
// waterSkyPictureUV (enhanced_water.inc) reads it back.
#pragma once
#include <simd/simd.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>

namespace bf {
inline constexpr int waterSkyWidth=512,waterSkyHeight=128;
// The direction a point of the picture shows.
inline simd::float3 waterSkyPictureDirection(float x,float y){
    const float around=(x-.5f)*6.2831853f,up=(1-y)*1.5707963f;
    return simd::float3{std::sin(around)*std::cos(up),std::sin(up),std::cos(around)*std::cos(up)};
}
// The picture, RGBA, from the sky's colour in each direction (0 to 1). forEach(count, work) may run
// the rows in parallel.
inline std::vector<uint8_t> makeWaterSkyPicture(int width,int height,const std::function<simd::float3(simd::float3)>& colourAt,
                                                const std::function<void(int,const std::function<void(int)>&)>& forEach={}){
    std::vector<uint8_t> out(size_t(std::max(width,0))*size_t(std::max(height,0))*4,255);
    const std::function<void(int)> row=[&](int y){
        for(int x=0;x<width;++x){
            const simd::float3 c=colourAt(waterSkyPictureDirection((float(x)+.5f)/float(width),(float(y)+.5f)/float(height)));
            uint8_t* p=&out[(size_t(y)*size_t(width)+size_t(x))*4];
            for(int i=0;i<3;++i)p[i]=uint8_t(std::lround(std::clamp(float(c[i]),0.f,1.f)*255));
        }
    };
    if(forEach)forEach(height,row);else for(int y=0;y<height;++y)row(y);
    return out;
}
}
