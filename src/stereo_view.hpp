// SPDX-License-Identifier: GPL-3.0-or-later
// Stereo views for the Vision Pro surround mode (phase 2, 2026-12-07). The headset works
// right-handed with -z forward; the game is left-handed with +z forward (camera.hpp).
// Both use reverse Z (near 1, far 0). Eye projections are lopsided, so anything that
// rebuilds a pixel's direction must take the projection's centre offset (columns[2].xy).
#pragma once
#include <simd/simd.h>
#include <array>
#include <cmath>
namespace bf::stereo {
inline simd::float4x4 flipZ(){simd::float4x4 m=matrix_identity_float4x4;m.columns[2].z=-1;return m;}
// A headset pose (right-handed) as the same pose in the game's left-handed axes.
inline simd::float4x4 leftHandedPose(const simd::float4x4& pose){return flipZ()*pose*flipZ();}
// A headset projection (made for -z forward) for points in the game's axes (+z forward).
inline simd::float4x4 leftHandedProjection(const simd::float4x4& projection){return projection*flipZ();}
// The same picture with another near and far plane (reverse Z), e.g. for the sky.
inline simd::float4x4 withReverseDepthRange(simd::float4x4 projection,float n,float f){
    projection.columns[2].z=n/(n-f);projection.columns[3].z=n*f/(f-n);return projection;
}
// For a pixel (px,py) of a width x height target, its view direction at z=1 is
// (px*r.x+r.z, py*r.y+r.w). A centred projection gives the game's old numbers.
inline simd::float4 screenRays(const simd::float4x4& p,float width,float height){
    return simd::float4{2/(width*p.columns[0].x),-2/(height*p.columns[1].y),
        (-1-p.columns[2].x)/p.columns[0].x,(1-p.columns[2].y)/p.columns[1].y};
}
// Full-screen sky rays: the direction at normalised screen (x,y) is r[0]*x+r[1]*y+r[2].
inline std::array<simd::float4,3> skyRays(const simd::float4x4& camera,const simd::float4x4& p){
    const simd::float4 right=camera.columns[0]/p.columns[0].x,up=camera.columns[1]/p.columns[1].y;
    return {right,up,camera.columns[2]-right*p.columns[2].x-up*p.columns[2].y};
}
// The game camera kept in its place and heading, without its pitch and roll: the
// surround's world stays level and the head does the looking.
inline simd::float4x4 levelCamera(const simd::float4x4& camera){
    simd::float3 ahead{camera.columns[2].x,0,camera.columns[2].z};
    if(simd::length(ahead)<1e-3f)ahead=simd::float3{camera.columns[1].x,0,camera.columns[1].z}; // straight down or up
    if(simd::length(ahead)<1e-3f)ahead=simd::float3{0,0,1};
    ahead=simd::normalize(ahead);
    const simd::float3 right=simd::normalize(simd::cross(simd::float3{0,1,0},ahead));
    simd::float4x4 level=matrix_identity_float4x4;
    level.columns[0]=simd::float4{right.x,right.y,right.z,0};level.columns[1]=simd::float4{0,1,0,0};
    level.columns[2]=simd::float4{ahead.x,0,ahead.z,0};level.columns[3]=camera.columns[3];
    return level;
}
// Where the surround began: the head's place and heading (right-handed), without its tilt.
inline simd::float4x4 startHeading(const simd::float4x4& head){
    simd::float3 back{head.columns[2].x,0,head.columns[2].z};
    if(simd::length(back)<1e-3f)back=simd::float3{-head.columns[1].x,0,-head.columns[1].z};
    if(simd::length(back)<1e-3f)back=simd::float3{0,0,1};
    back=simd::normalize(back);
    const simd::float3 right=simd::cross(simd::float3{0,1,0},back);
    simd::float4x4 start=matrix_identity_float4x4;
    start.columns[0]=simd::float4{right.x,right.y,right.z,0};start.columns[1]=simd::float4{0,1,0,0};
    start.columns[2]=simd::float4{back.x,0,back.z,0};start.columns[3]=head.columns[3];
    return start;
}
// One eye relative to where the surround began, in the game's axes: put it on the game
// camera (levelCamera) to draw that eye. start: the head when the surround began.
inline simd::float4x4 headRelativeEye(const simd::float4x4& start,const simd::float4x4& head,const simd::float4x4& eye){
    return leftHandedPose(simd::inverse(startHeading(start))*head*eye);
}
}
