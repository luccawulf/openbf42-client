// SPDX-License-Identifier: GPL-3.0-or-later
// Sun rays (0.15.0): through gaps in the clouds, trees and buildings. While the world is drawn the
// pixels where the sky shows are marked; after the frame a small pass walks from each pixel toward the
// sun through that mark and the volumetric clouds' light; the next frame adds the result, moved with
// the sun. Here: when they show, the sun's place on the screen, and where last frame's are read.
// docs/superpowers/specs/2026-12-05-ios-weather-design.md (0.15.0)
#pragma once
#include <simd/simd.h>
#include <algorithm>
#include <cmath>

namespace bf {
// How much of them shows (0 to 1): the sun ahead (ahead: its direction along the view's), full within
// the view (ndc within -1 to 1), fading out as it gets 0.6 of the view past the edge.
inline float sunRayReach(simd::float2 ndc,float ahead){
    if(!(ahead>.05f))return 0;
    const float edge=std::max(std::fabs(ndc.x),std::fabs(ndc.y)),t=std::clamp((1.6f-edge)/.6f,0.f,1.f);
    return t*t*(3-2*t);
}
// The screen's place (0 to 1, y down) of a point in the -1 to 1 view.
inline simd::float2 sunRayScreen(simd::float2 ndc){simd::float2 uv;uv.x=ndc.x*.5f+.5f;uv.y=.5f-ndc.y*.5f;return uv;}
// Which rays (0.16.0): Full where the GPU can mark the sky from a fragment shader (A11 and later);
// else only through the gaps in the volumetric clouds, laid over the open sky alone (the A10X); none
// without those clouds.
enum class SunRayKind {None,Full,CloudGaps};
inline SunRayKind sunRayKind(bool skyMarkable,bool volumetricClouds){
    if(skyMarkable)return SunRayKind::Full;
    return volumetricClouds?SunRayKind::CloudGaps:SunRayKind::None;
}
// Where in last frame's rays (made with the sun at `then`) this frame's pixel `uv` reads, the sun now at `now`.
inline simd::float2 sunRayLookup(simd::float2 uv,simd::float2 then,simd::float2 now){return uv-(now-then);}
}
