// SPDX-License-Identifier: GPL-3.0-or-later
// The unevenness lying snow fills (0.24.0): a 2-channel tile that repeats without a seam. r has detail down
// to a few centimetres of its 12 m, g only broad shapes, for a second read 170 m across that keeps the first
// from showing its repeats. Each 0 to 255, spread evenly.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace bf {
inline float snowTileNoise(float u,float v,int cells,uint32_t salt){ // u, v from 0 to 1, one smooth bump a cell
    auto value=[&](int x,int y){
        uint32_t h=uint32_t(((x%cells)+cells)%cells)*747796405u+uint32_t(((y%cells)+cells)%cells)*2891336453u+salt*1664525u+uint32_t(cells)*7919u;
        h^=h>>16;h*=0x7feb352du;h^=h>>15;h*=0x846ca68bu;h^=h>>16;return float(h&0xffff)/65535.f;
    };
    const float x=u*float(cells),y=v*float(cells);const int ix=int(std::floor(x)),iy=int(std::floor(y));
    float fx=x-float(ix),fy=y-float(iy);fx=fx*fx*(3-2*fx);fy=fy*fy*(3-2*fy);
    const float a=value(ix,iy)+(value(ix+1,iy)-value(ix,iy))*fx,b=value(ix,iy+1)+(value(ix+1,iy+1)-value(ix,iy+1))*fx;
    return a+(b-a)*fy;
}
inline std::vector<uint8_t> snowTile(int side){
    const size_t count=size_t(side)*size_t(side);std::vector<uint8_t> out(count*2);
    for(int channel=0;channel<2;++channel){
        std::vector<float> field(count);
        for(int y=0;y<side;++y)for(int x=0;x<side;++x){
            const float u=(float(x)+.5f)/float(side),v=(float(y)+.5f)/float(side);float sum=0,part=1;
            for(int octave=0,cells=channel?3:4;octave<(channel?3:6);++octave,cells*=2,part*=.55f)sum+=part*snowTileNoise(u,v,cells,uint32_t(octave+11*channel));
            field[size_t(y)*size_t(side)+size_t(x)]=sum;
        }
        std::vector<float> order=field;std::sort(order.begin(),order.end()); // each texel by its rank: every depth covers its share
        for(size_t i=0;i<count;++i)out[i*2+size_t(channel)]=uint8_t(std::min<size_t>(255,size_t(std::lower_bound(order.begin(),order.end(),field[i])-order.begin())*256/count));
    }
    return out;
}
}
