// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <simd/simd.h>
#include <cmath>

namespace bf {
struct TreeSwaySettings {
    simd::float2 direction{};
    float rangeDegrees=1,primaryRate=.2f,windFactor=0,secondaryRate=0;
    bool enabled=false,hasSecondaryRate=false;
};
struct SceneTreeSway : TreeSwaySettings {
    simd::float3 phasesAndSpeed{};
};
inline simd::float2 originalNormalizedTreeSwayDirection(simd::float2 dir){
    const float lengthSquared=std::fma(dir.x,dir.x,dir.y*dir.y);
    if(std::fabs(lengthSquared-1.f)<0x1p-23f)return dir;
    if(lengthSquared<0x1p-46f)return {0,0};
    return dir*(1.f/float(std::sqrt(double(lengthSquared))));
}

template<class Uniform>
simd::float2 originalTreeSwayDirection(Uniform&& uniform){
    constexpr float turn=6.283185482025146484375f;
    const float angle=turn*uniform();
    simd::float2 dir={float(std::cos(double(angle))),float(std::sin(double(angle)))};
    // TreeMeshTemplate constructor passes another sample as an unused FP argument.
    (void)uniform();
    return originalNormalizedTreeSwayDirection(dir);
}
template<class Uniform>
simd::float3 originalTreeSwayPhases(Uniform&& uniform){
    constexpr float turn=6.283185482025146484375f;
    return {turn*uniform(),turn*uniform(),std::fma(.4f,uniform(),1.f)};
}
}
