// SPDX-License-Identifier: GPL-3.0-or-later
// Where soldiers and vehicles near the viewer cast their shadow: a square seen
// from the sun, and the way from a drawn pixel back to its place on that square.
#pragma once
#include <algorithm>
#include <cmath>
#include <simd/simd.h>

namespace bf {
// Unit vector towards the sun. A very low one would stretch shadows out of the square.
inline simd::float3 shadowSun(simd::float3 sun){
    constexpr float lowest=.3f;const float length=simd::length(sun);
    if(!(length>1e-4f))return {0,1,0};
    sun=sun/length;if(sun.y>=lowest)return sun;
    const float flat=std::sqrt(sun.x*sun.x+sun.z*sun.z);if(!(flat>1e-4f))return {0,1,0};
    const float scale=std::sqrt(1-lowest*lowest)/flat;return {sun.x*scale,lowest,sun.z*scale};
}
// World position to shadow map clip space. radius is half the square's side, depth
// how far it reaches towards and away from the sun. 0 is nearest to the sun.
inline simd::float4x4 sunShadowMatrix(simd::float3 sunVector,simd::float3 eye,float radius,float depth,int size){
    const simd::float3 sun=shadowSun(sunVector),up=std::fabs(sun.y)>.99f?simd::float3{0,0,1}:simd::float3{0,1,0};
    const simd::float3 x=simd::normalize(simd::cross(up,sun)),y=simd::cross(sun,x);
    const float texel=2*radius/float(size); // the square moves in whole texels, so edges do not crawl
    const float atX=std::floor(simd::dot(eye,x)/texel)*texel,atY=std::floor(simd::dot(eye,y)/texel)*texel;
    const float deep=.5f/depth,nearest=simd::dot(eye,sun)+depth;
    return simd::float4x4{simd::float4{x.x/radius,y.x/radius,-sun.x*deep,0},simd::float4{x.y/radius,y.y/radius,-sun.y*deep,0},
        simd::float4{x.z/radius,y.z/radius,-sun.z*deep,0},simd::float4{-atX/radius,-atY/radius,nearest*deep,1}};
}
// Normalized device coordinates of the main view to shadow map clip space. Works
// from the eye, so that large map coordinates do not cost precision.
inline simd::float4x4 screenToShadow(const simd::float4x4& shadow,simd::float3 eye,const simd::float4x4& projection,simd::float4x4 view){
    simd::float4x4 relative=shadow;relative.columns[3]=shadow*simd::float4{eye.x,eye.y,eye.z,1};
    view.columns[3]=simd::float4{0,0,0,1};
    return relative*simd::inverse(projection*view);
}
// What is left of the light in a shadow: the map's shade against its full light.
inline float shadowStrength(simd::float3 ambient,simd::float3 diffuse){
    const float shade=ambient.x+ambient.y+ambient.z,light=shade+diffuse.x+diffuse.y+diffuse.z;
    return light>1e-4f?std::clamp(shade/light,.35f,.75f):.6f;
}
}
