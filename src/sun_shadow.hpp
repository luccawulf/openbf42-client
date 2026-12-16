// SPDX-License-Identifier: GPL-3.0-or-later
// Where soldiers and vehicles near the viewer cast their shadow: a square seen
// from the sun, and the way from a drawn pixel back to its place on that square.
#pragma once
#include <algorithm>
#include <cmath>
#include <simd/simd.h>

namespace bf {
#define OPENBF42_SHADOW_LIGHT(...) __VA_ARGS__
#include "shadow_light.inc"
#undef OPENBF42_SHADOW_LIGHT
// Unit vector towards the sun. A very low one would stretch shadows out of the square.
inline simd::float3 shadowSun(simd::float3 sun){
    constexpr float lowest=.3f;const float length=simd::length(sun);
    if(!(length>1e-4f))return {0,1,0};
    sun=sun/length;if(sun.y>=lowest)return sun;
    const float flat=std::sqrt(sun.x*sun.x+sun.z*sun.z);if(!(flat>1e-4f))return {0,1,0};
    const float scale=std::sqrt(1-lowest*lowest)/flat;return {sun.x*scale,lowest,sun.z*scale};
}
// The square's axes as seen from the sun.
inline void shadowAxes(simd::float3 sun,simd::float3& x,simd::float3& y){
    const simd::float3 up=std::fabs(sun.y)>.99f?simd::float3{0,0,1}:simd::float3{0,1,0};
    x=simd::normalize(simd::cross(up,sun));y=simd::cross(sun,x);
}
// World position to shadow map clip space. radius is half the square's side; towardSun and
// awayFromSun how far it reaches from the eye along the sun's direction. 0 is nearest to the sun.
inline simd::float4x4 sunShadowMatrixReaching(simd::float3 sunVector,simd::float3 eye,float radius,float towardSun,float awayFromSun,int size){
    const simd::float3 sun=shadowSun(sunVector);simd::float3 x,y;shadowAxes(sun,x,y);
    const float texel=2*radius/float(size); // the square moves in whole texels, so edges do not crawl
    const float atX=std::floor(simd::dot(eye,x)/texel)*texel,atY=std::floor(simd::dot(eye,y)/texel)*texel;
    const float deep=1/(towardSun+awayFromSun),nearest=simd::dot(eye,sun)+towardSun;
    return simd::float4x4{simd::float4{x.x/radius,y.x/radius,-sun.x*deep,0},simd::float4{x.y/radius,y.y/radius,-sun.y*deep,0},
        simd::float4{x.z/radius,y.z/radius,-sun.z*deep,0},simd::float4{-atX/radius,-atY/radius,nearest*deep,1}};
}
// The same depth both ways from the eye. (A name of its own: Apple's compiler can't pick between
// overloads for a braced float3.)
inline simd::float4x4 sunShadowMatrix(simd::float3 sunVector,simd::float3 eye,float radius,float depth,int size){
    return sunShadowMatrixReaching(sunVector,eye,radius,depth,depth,size);
}
// Long shadows: how far the map reaches along the sun from an eye `eyeHeight` up, so that things up
// to `highest` (planes near the flight ceiling) cast into it and the ground down to `lowest`
// receives, across the whole square `radius` either side: its far corners sit higher or lower
// along the sun than the eye, by radius x cos / sin of the sun's height. 50 m spare at both ends.
struct ShadowReach {float towardSun,awayFromSun;};
inline ShadowReach shadowReach(simd::float3 sunVector,float eyeHeight,float lowest,float highest,float radius){
    const float up=shadowSun(sunVector).y,slope=radius*std::sqrt(std::max(1-up*up,0.f))/up; // up is at least .3
    return {std::max(highest-eyeHeight,0.f)/up+slope+50,std::max(eyeHeight-lowest,0.f)/up+slope+50};
}
// Whether something at `position` throws its shadow into the square `radius` either side of the
// eye, as the sun sees it, however high it is.
inline bool castsIntoShadowSquare(simd::float3 sunVector,simd::float3 eye,simd::float3 position,float radius){
    simd::float3 x,y;shadowAxes(shadowSun(sunVector),x,y);const simd::float3 d=position-eye;
    return std::fabs(simd::dot(d,x))<=radius&&std::fabs(simd::dot(d,y))<=radius;
}
// With long shadows on, whether something casts wholly inside the near map: within `radius` of its
// middle as the sun sees it, and within `depth` of the eye along the sun.
inline bool castsIntoNearShadow(simd::float3 sunVector,simd::float3 eye,simd::float3 position,float radius,float depth){
    return castsIntoShadowSquare(sunVector,eye,position,radius)&&std::fabs(simd::dot(position-eye,shadowSun(sunVector)))<=depth;
}
// Long shadows reach this far either side of the player (half the square), for things as high as
// planes near the flight ceiling, onto ground as low as the sea floor.
inline constexpr float longShadowRadius=250,longShadowLowest=-100,longShadowHighest=1500;
// The depth offset that keeps a surface from shadowing itself: `metres` in a map `span` metres deep.
inline float shadowDepthOffset(float metres,float span){return metres/std::max(span,1.f);}
// Normalized device coordinates of the main view to shadow map clip space. Works
// from the eye, so that large map coordinates do not cost precision.
inline simd::float4x4 screenToShadow(const simd::float4x4& shadow,simd::float3 eye,const simd::float4x4& projection,simd::float4x4 view){
    simd::float4x4 relative=shadow;relative.columns[3]=shadow*simd::float4{eye.x,eye.y,eye.z,1};
    view.columns[3]=simd::float4{0,0,0,1};
    return relative*simd::inverse(projection*view);
}
// Put after a screenToShadow matrix (on its right) when the scene fills only the depths from zn to 1, as build 248
// draws maps whose view is shorter than the water's: the depth as the projection made it.
inline simd::float4x4 screenDepthWithin(float zn){
    simd::float4x4 m=matrix_identity_float4x4;const float share=1/(1-zn);
    m.columns[2].z=share;m.columns[3].z=-zn*share;return m;
}
// What is left of the light in a shadow: the map's shade against its full light.
inline float shadowStrength(simd::float3 ambient,simd::float3 diffuse){
    const float shade=ambient.x+ambient.y+ambient.z,light=shade+diffuse.x+diffuse.y+diffuse.z;
    return light>1e-4f?std::clamp(shade/light,.35f,.75f):.6f;
}
}
