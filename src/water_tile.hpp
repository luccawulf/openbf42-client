// SPDX-License-Identifier: GPL-3.0-or-later
// The Enhanced water's waves, worked out once instead of for every pixel: a square of sea that
// repeats seamlessly, made of 64 waves, stored in a small texture with its mipmaps. The shader
// lays it over the water four times, each copy turned and sized differently, so the sum never
// repeats (enhanced_water.inc). Plus a smaller texture of slow random "weather": where the sea is
// rougher or calmer, darker or lighter. Plain C++ so it can be tested on any machine.
#pragma once
#include "dds.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace bf {
// How the wave tile's numbers sit in its 8-bit channels; enhanced_water.inc reads them back the same way.
constexpr float waterTileSlopeRange=.4f;   // red and green: the slope along the tile's u and v, -0.4 to 0.4
constexpr float waterTileHeightRange=.01f; // blue: the height, in tile lengths, -0.01 to 0.01
constexpr float waterTileRmsRange=.4f;     // alpha: the root of the mean squared slope under the texel, 0 to 0.4
// The slope's variance over the whole tile, shared out evenly among the waves: a gentle sea.
constexpr double waterTileSlopeVariance=.008;
inline uint8_t waterTileByte(float x){return uint8_t(std::lround(std::clamp(x,0.f,1.f)*255.f));}

struct WaterTileWave {int m,n;double steepness,phase;}; // m and n times across the tile along u and v
// 64 waves that each fit the tile a whole number of times both ways, so it repeats seamlessly:
// 2 to 40 times across (half the tile down to a fortieth), spread around the tile's u axis, the
// long ones within 0.5 radians of it and the short ones to 1.3, with directions and starting
// phases from golden-ratio sequences. The u axis is the wind's direction.
inline std::vector<WaterTileWave> waterTileWaves(){
    std::vector<WaterTileWave> waves;
    const int count=64;
    for(int i=0;i<count;++i){
        const double across=2*std::pow(20.,i/double(count-1));
        const double spread=.5+.8*i/double(count-1);
        const double turn=spread*(2*std::fmod(i*.6180339887+.31,1.)-1);
        const int m=int(std::lround(across*std::cos(turn))),n=int(std::lround(across*std::sin(turn)));
        if(m==0&&n==0)continue;
        bool taken=false;for(const auto& w:waves)taken=taken||(w.m==m&&w.n==n); // two waves alike would add into one
        if(taken)continue;
        waves.push_back({m,n,0,2*3.14159265358979*std::fmod(i*.7548776662+.13,1.)});
    }
    for(auto& w:waves)w.steepness=std::sqrt(2*waterTileSlopeVariance/waves.size()); // each wave's mean squared slope is half its steepness squared
    return waves;
}

// Mipmaps of float planes by averaging 2x2 blocks; levels[0] is the full size.
inline std::vector<std::vector<std::vector<float>>> waterTileMipmaps(std::vector<std::vector<float>> planes,int size){
    std::vector<std::vector<std::vector<float>>> levels{planes};
    for(int s=size/2;s>=1;s/=2){
        const auto& from=levels.back();std::vector<std::vector<float>> to(from.size(),std::vector<float>(size_t(s)*s));
        for(size_t c=0;c<from.size();++c)for(int y=0;y<s;++y)for(int x=0;x<s;++x){
            const auto at=[&](int px,int py){return from[c][size_t(py)*(s*2)+px];};
            to[c][size_t(y)*s+x]=(at(2*x,2*y)+at(2*x+1,2*y)+at(2*x,2*y+1)+at(2*x+1,2*y+1))*.25f;
        }
        levels.push_back(std::move(to));
    }
    return levels;
}

// The wave tile, size texels square (a power of two), with every mipmap level down to 1x1.
// Red and green hold the slope, blue the height, alpha the root of the mean squared slope under the
// texel: at full size that is just the slope, further down it keeps the slope of the waves the
// averaging smoothed away, which the shader turns into roughness.
inline std::vector<Image> waterWaveTile(int size){
    const size_t texels=size_t(size)*size;
    std::vector<std::vector<float>> planes(4,std::vector<float>(texels,0.f)); // slope u, slope v, height, mean squared slope
    std::vector<double> su(texels,0.),sv(texels,0.),height(texels,0.);
    const double pi2=2*3.14159265358979;
    for(const auto& w:waterTileWaves()){
        const double across=std::sqrt(double(w.m*w.m+w.n*w.n));
        const double amplitude=w.steepness/(pi2*across),alongU=w.steepness*w.m/across,alongV=w.steepness*w.n/across;
        const double stepC=std::cos(pi2*w.m/size),stepS=std::sin(pi2*w.m/size); // one texel along u turns the phase this much
        for(int y=0;y<size;++y){
            double c=std::cos(pi2*w.n*y/size+w.phase),s=std::sin(pi2*w.n*y/size+w.phase);
            for(int x=0;x<size;++x){
                const size_t i=size_t(y)*size+x;
                height[i]+=amplitude*s;su[i]+=alongU*c;sv[i]+=alongV*c;
                const double nc=c*stepC-s*stepS;s=s*stepC+c*stepS;c=nc;
            }
        }
    }
    for(size_t i=0;i<texels;++i){planes[0][i]=float(su[i]);planes[1][i]=float(sv[i]);planes[2][i]=float(height[i]);planes[3][i]=float(su[i]*su[i]+sv[i]*sv[i]);}
    std::vector<Image> out;int s=size;
    for(const auto& level:waterTileMipmaps(std::move(planes),size)){
        Image image;image.width=image.height=uint32_t(s);image.rgba.resize(size_t(s)*s*4);
        for(size_t i=0;i<size_t(s)*s;++i){
            image.rgba[i*4]=waterTileByte(.5f+level[0][i]/(2*waterTileSlopeRange));
            image.rgba[i*4+1]=waterTileByte(.5f+level[1][i]/(2*waterTileSlopeRange));
            image.rgba[i*4+2]=waterTileByte(.5f+level[2][i]/(2*waterTileHeightRange));
            image.rgba[i*4+3]=waterTileByte(std::sqrt(level[3][i])/waterTileRmsRange);
        }
        out.push_back(std::move(image));s/=2;
    }
    return out;
}

// Two smooth random fields, red and green, from 0 to 1, over a square that repeats seamlessly:
// cells x cells random values, blended smoothly, size texels square, with mipmaps.
inline std::vector<Image> waterWeatherTile(int size,int cells){
    auto random=[](uint32_t x,uint32_t y,uint32_t channel){ // a repeatable number from 0 to 1 per cell
        uint32_t h=x*374761393u+y*668265263u+channel*2246822519u;h=(h^(h>>13))*1274126177u;h^=h>>16;
        return (h&0xffffu)/65535.f;
    };
    auto smooth=[](float t){return t*t*t*(t*(t*6-15)+10);};
    std::vector<std::vector<float>> planes(2,std::vector<float>(size_t(size)*size));
    for(int c=0;c<2;++c)for(int y=0;y<size;++y)for(int x=0;x<size;++x){
        const float fx=float(x)*cells/size,fy=float(y)*cells/size;
        const int x0=int(fx),y0=int(fy);const float tx=smooth(fx-x0),ty=smooth(fy-y0);
        const uint32_t x1=uint32_t((x0+1)%cells),y1=uint32_t((y0+1)%cells);
        const float a=random(x0,y0,c),b=random(x1,y0,c),d=random(x0,y1,c),e=random(x1,y1,c);
        planes[c][size_t(y)*size+x]=(a+(b-a)*tx)*(1-ty)+(d+(e-d)*tx)*ty;
    }
    std::vector<Image> out;int s=size;
    for(const auto& level:waterTileMipmaps(std::move(planes),size)){
        Image image;image.width=image.height=uint32_t(s);image.rgba.resize(size_t(s)*s*4);
        for(size_t i=0;i<size_t(s)*s;++i){image.rgba[i*4]=waterTileByte(level[0][i]);image.rgba[i*4+1]=waterTileByte(level[1][i]);image.rgba[i*4+2]=0;image.rgba[i*4+3]=255;}
        out.push_back(std::move(image));s/=2;
    }
    return out;
}
}
