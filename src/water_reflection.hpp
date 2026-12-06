// SPDX-License-Identifier: GPL-3.0-or-later
// Ray-traced water reflections (0.19.0), the plain part: how finely the terrain is built for the rays, the
// picture's size, why the reflections are off on a map, and the ray mirrored off the sea, which the trace
// kernel (water_reflection_shader.hpp) repeats in Metal.
// docs/superpowers/specs/2026-12-06-ios-raytraced-water-reflections-design.md
#pragma once
#include <simd/simd.h>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace bf {
// Every sample up to 512 cells a side, every second on 1024 maps: at most 512 x 512 cells.
inline uint32_t reflectionTerrainStep(uint32_t side){uint32_t step=1;while(side/step>512)step*=2;return step;}
inline uint64_t reflectionTerrainTriangles(uint32_t side){const uint64_t cells=side/reflectionTerrainStep(side);return 2*cells*cells;}
// A quarter of the screen, as the clouds.
struct ReflectionPicture {int width,height;};
inline ReflectionPicture reflectionPicture(int drawableWidth,int drawableHeight){return {std::max(1,drawableWidth/4),std::max(1,drawableHeight/4)};}
enum class ReflectionState {On,NoHardware,SettingOff,OriginalWater,NoSea};
// choice: the Reflections setting, 0 Sky, 1 Ray-traced. enhancedWater: the Water setting, not whether this map shows it.
inline ReflectionState reflectionState(bool available,int choice,bool enhancedWater,bool sea){
    if(!available)return ReflectionState::NoHardware;
    if(choice!=1)return ReflectionState::SettingOff;
    if(!enhancedWater)return ReflectionState::OriginalWater;
    return sea?ReflectionState::On:ReflectionState::NoSea;
}
inline const char* reflectionOffReason(ReflectionState state){
    switch(state){
    case ReflectionState::NoHardware:return "no ray tracing hardware";
    case ReflectionState::SettingOff:return "setting off";
    case ReflectionState::OriginalWater:return "Original water";
    case ReflectionState::NoSea:return "no sea";
    default:return "";
    }
}
// The eye's ray meeting the sea (the plane y = sea), mirrored: from 5 cm above the point it meets, upwards.
// No hit for a ray level with or above the horizon, an eye on or under the water, or a sea beyond the view.
struct SeaMirror {bool hit=false;simd::float3 origin{0,0,0},direction{0,0,0};float travelled=0;};
inline SeaMirror mirrorOffSea(simd::float3 eye,simd::float3 direction,float sea,float viewDistance){
    SeaMirror m;
    if(direction.y>=-1e-4f||eye.y<=sea)return m;
    const float travelled=(eye.y-sea)/-direction.y;
    if(travelled>viewDistance)return m;
    m.hit=true;m.travelled=travelled;
    m.origin=eye+direction*travelled;m.origin.y=sea+.05f;
    m.direction=direction;m.direction.y=-direction.y;
    return m;
}
// The colour the rays found, fogged over the way from the sea to the hit only (fogRange: start, end, on): the
// water's own fog then covers the eye's distance to the sea, with the air's tint and the weather's dimming.
// The trace kernel repeats this.
inline simd::float3 reflectionFog(simd::float3 colour,float hitDistance,simd::float4 fogRange,simd::float3 fogColour){
    const float visibility=fogRange.z>0?std::clamp((fogRange.y-hitDistance)/(fogRange.y-fogRange.x),0.f,1.f):1.f;
    return fogColour+(colour-fogColour)*visibility;
}
// The picture over the sky reflection: its colours are already multiplied by their cover (a miss is 0,0,0,0), so
// filtering and mips leave them right. The water shader repeats this.
inline simd::float3 reflectionOverSky(simd::float3 sky,simd::float4 land){return sky*(1-land.w)+simd::float3{land.x,land.y,land.z};}
}
