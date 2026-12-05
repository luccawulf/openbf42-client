// SPDX-License-Identifier: GPL-3.0-or-later
// The time of day and the air (0.15.0): the map's own day, or a dawn with ground mist (after the
// Daybreak of ZaliaS's Battlefield 1943 Reborn, used with his permission), and the wet look of rain.
// The sun stays where the map has it: its lightmaps and shadows are baked from there.
// docs/superpowers/specs/2026-12-05-ios-weather-design.md (0.15.0)
#pragma once
#include "weather.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace bf {
namespace air {
using std::exp;using std::fabs;
#define OPENBF42_ATMOSPHERE(...) __VA_ARGS__
#include "atmosphere.inc"
#undef OPENBF42_ATMOSPHERE
}

enum class TimeOfDay {Day,Dawn};
inline const char* timeOfDayName(TimeOfDay t){return t==TimeOfDay::Dawn?"dawn":"day";}
// The setting (0 Day, 1 Dawn, 2 Random) for a map: Random gives a dawn one map in three. A night map
// keeps its night.
inline TimeOfDay chooseTimeOfDay(int setting,uint32_t seed,bool nightMap=false){
    if(nightMap)return TimeOfDay::Day;
    if(setting==1)return TimeOfDay::Dawn;
    if(setting==2)return weatherHash(seed^0x51ed270bu)%3==0?TimeOfDay::Dawn:TimeOfDay::Day;
    return TimeOfDay::Day;
}

// How the air changes the map's look. Neutral by day in the dry.
struct AtmosphereLook {
    simd::float3 tint{1,1,1};          // the lit world's colour (dawn's warm, lower light)
    simd::float3 fogTint{1,1,1};       // the fog's colour moved towards this...
    float fogTintAmount=0;             // ...by this much
    float fogNear=1;                   // the fog's start and end, times this
    float mistDensity=0,mistFalloff=16; // per metre at the lowest ground, and how fast it thins with height
    simd::float3 mistTint{1,1,1};      // the mist's colour: the fog's, times this (lit by the low sun)
    simd::float3 skyHorizon{0,0,0},skyZenith{0,0,0};float skyAmount=0; // a gradient laid over the painted sky
    simd::float3 sunTint{1,1,1};       // the sun's light on the clouds, the rain and the flare
    float wet=0,sheen=0;               // how wet the world is, and how much its upward faces show the sky
};
inline AtmosphereLook atmosphereLook(TimeOfDay t,const WeatherLook& w){
    AtmosphereLook a;
    a.wet=std::clamp(w.rain,0.f,1.f);a.sheen=a.wet>0?.35f+.3f*std::clamp(w.overcast,0.f,1.f):0.f;
    if(t==TimeOfDay::Dawn){
        a.tint={.95f,.78f,.66f};
        a.fogTint={1.f,.66f,.5f};a.fogTintAmount=.55f;a.fogNear=.75f;
        a.mistDensity=.015f;a.mistFalloff=16;a.mistTint={1.15f,1.05f,1.f};
        a.skyHorizon={1.f,.6f,.4f};a.skyZenith={.32f,.36f,.55f};a.skyAmount=.5f*(1-.6f*std::clamp(w.overcast,0.f,1.f));
        a.sunTint={1.f,.72f,.5f};
    }
    return a;
}
// The lowest the mist lies: the water, or on a dry map its lowest ground.
inline float mistBase(float waterLevel,float lowestGround){return std::max(waterLevel,lowestGround);}
// The ground's slopes for the wet look (0.16.0): a normal for each height sample (heights[z*side+x],
// cells worldSize/side apart), from its neighbours either side, as RGBA8 (x, y, z from -1..1 to 0..255,
// alpha 255). Read smoothly by the terrain's shaders, so the shine follows the hills, not the triangles.
inline std::vector<uint8_t> groundNormals(const std::vector<float>& heights,uint32_t side,float worldSize){
    std::vector<uint8_t> out(size_t(side)*side*4,255);
    if(side<2||heights.size()<size_t(side)*side)return out;
    const float cell=worldSize/float(side);
    auto h=[&](int x,int z){x=std::clamp(x,0,int(side)-1);z=std::clamp(z,0,int(side)-1);return heights[size_t(z)*side+size_t(x)];};
    auto byte=[](float v){return uint8_t(std::lround(std::clamp(v*.5f+.5f,0.f,1.f)*255));};
    for(int z=0;z<int(side);++z)for(int x=0;x<int(side);++x){
        const int x0=std::max(x-1,0),x1=std::min(x+1,int(side)-1),z0=std::max(z-1,0),z1=std::min(z+1,int(side)-1);
        const float dx=(h(x1,z)-h(x0,z))/(float(x1-x0)*cell),dz=(h(x,z1)-h(x,z0))/(float(z1-z0)*cell);
        const float len=std::sqrt(dx*dx+1+dz*dz);
        uint8_t* p=&out[(size_t(z)*side+size_t(x))*4];p[0]=byte(-dx/len);p[1]=byte(1/len);p[2]=byte(-dz/len);p[3]=255;
    }
    return out;
}
// The same for each halving down to one sample (mipmaps): heights averaged in squares of four, the
// cells twice as far apart. A side that doesn't halve evenly stops there.
inline std::vector<std::vector<uint8_t>> groundNormalLevels(std::vector<float> heights,uint32_t side,float worldSize){
    std::vector<std::vector<uint8_t>> levels;
    while(side>=1){
        levels.push_back(groundNormals(heights,side,worldSize));
        if(side==1||side%2)break;
        const uint32_t half=side/2;std::vector<float> next(size_t(half)*half);
        for(uint32_t z=0;z<half;++z)for(uint32_t x=0;x<half;++x){
            const size_t i=size_t(2*z)*side+2*x;next[size_t(z)*half+x]=.25f*(heights[i]+heights[i+1]+heights[i+side]+heights[i+side+1]);
        }
        heights.swap(next);side=half;
    }
    return levels;
}
}
