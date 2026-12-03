// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <simd/simd.h>
#include <algorithm>
#include <cmath>

namespace bf {
// Ambient TreeMesh draw transform, in local model space. realDraw rebuilds
// the scaled placement before applying this change to its three basis axes.
inline simd::float4x4 treeAmbientSway(simd::float2 direction, simd::float3 phasesAndSpeed,
    float rangeDegrees, float elapsedSeconds, float distanceSquared, float viewLodScale=1.f,
    float primaryRate=.2f, float windFactor=0.f, float secondaryRate=0.f,
    float lodDistance=40.f, float fadeFactor=.7f) {
    const float distance=lodDistance*viewLodScale;
    const float limitSquared=distance*distance;
    if (distanceSquared>=limitSquared || rangeDegrees==0.f) return matrix_identity_float4x4;
    const float band=distance*fadeFactor;
    const float fade=band==0.f ? 1.f : std::clamp((limitSquared-distanceSquared)/(band*band),0.f,1.f);
    const auto oscillator=[&](float phase,float templateRate) {
        const float rate=phasesAndSpeed.z*templateRate;
        const float argument=std::fma(6.2831854820251465f*rate,elapsedSeconds,phase*rate);
        // The retail trigonometric wrapper clamps even for long running rounds.
        return float(std::sin(double(std::clamp(argument,-1000.f,1000.f))));
    };
    const float wave=oscillator(phasesAndSpeed.x,primaryRate);
    simd::float2 degrees=wave*(direction*rangeDegrees);
    if (windFactor!=0.f) {
        // SwayerTemplate::setSwayDirection stores these two sign-dependent
        // components alongside the primary direction.
        const simd::float2 secondary={-std::abs(direction.y),std::abs(direction.x)};
        const float wind=windFactor*oscillator(phasesAndSpeed.y,secondaryRate);
        degrees={std::fma(wind,secondary.x*rangeDegrees,degrees.x),
                 std::fma(wind,secondary.y*rangeDegrees,degrees.y)};
    }
    const auto radians=degrees*fade*.01745329238474369f;
    const float x=std::clamp(radians.x,-1000.f,1000.f);
    const float z=std::clamp(radians.y,-1000.f,1000.f);
    const float sx=float(std::sin(double(x))),cx=float(std::cos(double(x)));
    const float sz=float(std::sin(double(z))),cz=float(std::cos(double(z)));
    // getSwayMatrix builds X then calls rotMult with retail's Z rotation.
    // realDraw overwrites each column of the placement before calculating
    // the next. Preserve those intermediate values in a local basis so a
    // batched mesh produces the same transform about its own origin.
    simd::float4x4 result=matrix_identity_float4x4;
    result.columns[0]={cz,-sz,0,0};
    result.columns[1]=result.columns[0]*(sz*cx)+result.columns[1]*(cz*cx)+result.columns[2]*sx;
    result.columns[2]=result.columns[0]*(-sz*sx)+result.columns[1]*(-cz*sx)+result.columns[2]*cx;
    return result;
}
}
